// 3 Tasks - phone side.
//
// This code runs inside the Pebble app on the phone. It does three jobs:
//   1. Shows the settings page (built by Clay) with the task box.
//   2. Keeps the list you typed, and sends it to the watch when you press Save.
//   3. Listens for tasks completed on the watch and removes them from the box.
//
// How the phone and the watch stay in step
// ----------------------------------------
// Every time a list is sent to the watch it gets a new "version" number, and
// each task is known by its position in that list (0, 1, 2 ...).
//   - Phone -> watch: the whole list, with its version.
//   - Watch -> phone: "I have version V, and tasks 3 and 7 of it are done."
// When the watch app opens, the phone says hello, the watch answers with its
// version and anything completed since, and the phone re-sends the list only
// if the watch has a different version.

var Clay = require('@rebble/clay');
var clayConfig = require('./config');
var textareaComponent = require('./textarea');
var pageStyle = require('./page-style');

// We handle opening and closing the settings page ourselves (below) instead of
// letting Clay send the box's text straight to the watch. pageStyle sets the
// button colours and keeps items full width (see page-style.js).
var clay = new Clay(clayConfig, pageStyle, { autoHandleEvents: false });
clay.registerComponent(textareaComponent);

// ---------------------------------------------------------------------------
// Limits (must match the watch code)
// ---------------------------------------------------------------------------

var MAX_TASKS = 100;        // most tasks the watch holds at once
var MAX_TASK_BYTES = 200;   // longest task, in bytes (200 plain letters)
var CHUNK_BYTES = 900;      // most task text sent to the watch in one message
var SEND_RETRIES = 3;       // tries per message before giving up

var STORAGE_KEY = 'three-tasks-state';

// ---------------------------------------------------------------------------
// The list, as stored on the phone
// ---------------------------------------------------------------------------
//
// state.version   the version number of the list last sent to the watch
//                 (0 = nothing has ever been saved on this phone)
// state.items     that list: [{ text: 'Buy milk', done: false }, ...]
// state.overflow  tasks beyond the first 100; they stay on the phone and are
//                 sent once there is room

function loadState() {
  try {
    var state = JSON.parse(localStorage.getItem(STORAGE_KEY));
    if (state && Array.isArray(state.items)) {
      state.overflow = state.overflow || [];
      return state;
    }
  } catch (e) {
    console.log('Could not read saved tasks: ' + e);
  }
  return { version: 0, items: [], overflow: [] };
}

function saveState(state) {
  localStorage.setItem(STORAGE_KEY, JSON.stringify(state));
}

// Every task still to do, in order: what belongs in the settings box.
function remainingTexts(state) {
  var texts = [];
  state.items.forEach(function(item) {
    if (!item.done) {
      texts.push(item.text);
    }
  });
  return texts.concat(state.overflow);
}

// A fresh version number. Based on the clock so two lists never share one.
function newVersion(previous) {
  var version = Math.floor(Date.now() / 1000);
  return version > previous ? version : previous + 1;
}

// Replaces the list with the given tasks, under a new version number.
function rebuildState(state, texts) {
  state.version = newVersion(state.version);
  state.items = texts.slice(0, MAX_TASKS).map(function(text) {
    return { text: text, done: false };
  });
  state.overflow = texts.slice(MAX_TASKS);
}

// ---------------------------------------------------------------------------
// Tidying the text typed into the box
// ---------------------------------------------------------------------------

// Size of a piece of text once sent to the watch, in bytes. Plain letters are
// one byte each; accented letters and emoji are more.
function byteLength(text) {
  return unescape(encodeURIComponent(text)).length;
}

// Shortens text to fit the watch's limit without cutting a character in half.
function fitToLimit(text) {
  while (byteLength(text) > MAX_TASK_BYTES) {
    var cut = text.length - 1;
    var code = text.charCodeAt(cut);
    if (code >= 0xDC00 && code <= 0xDFFF && cut > 0) {
      cut--;  // don't split a two-part character such as an emoji
    }
    text = text.slice(0, cut);
  }
  return text;
}

// Turns the box's text into a list of tasks: one per line, spaces trimmed from
// both ends, blank lines dropped. Duplicates are kept.
function parseTasks(boxText) {
  var tasks = [];
  String(boxText || '').split(/\r\n|\r|\n/).forEach(function(line) {
    var task = fitToLimit(line.trim()).trim();
    if (task.length > 0) {
      tasks.push(task);
    }
  });
  return tasks;
}

// ---------------------------------------------------------------------------
// Sending the list to the watch
// ---------------------------------------------------------------------------

var sending = false;      // a list is being sent right now
var sendAgain = false;    // the list changed while sending; send once more
var awaitingHello = false; // we said hello and the watch has not answered yet

// Splits the list into messages small enough for the watch to receive.
function buildMessages(state) {
  var messages = [];
  var total = state.items.length;
  var first = 0;
  var lines = [];
  var bytes = 0;

  function flush() {
    messages.push({
      LIST_VERSION: state.version,
      LIST_TOTAL: total,
      CHUNK_FIRST: first,
      CHUNK_TEXT: lines.join('\n')
    });
    first += lines.length;
    lines = [];
    bytes = 0;
  }

  state.items.forEach(function(item) {
    var size = byteLength(item.text) + 1;
    if (lines.length > 0 && bytes + size > CHUNK_BYTES) {
      flush();
    }
    lines.push(item.text);
    bytes += size;
  });
  // The last message. An empty list still sends one, to clear the watch.
  if (lines.length > 0 || messages.length === 0) {
    flush();
  }
  return messages;
}

function sendList() {
  if (sending) {
    sendAgain = true;
    return;
  }
  sending = true;
  var state = loadState();
  var messages = buildMessages(state);
  var index = 0;
  var triesLeft = SEND_RETRIES;

  function finish(ok) {
    sending = false;
    console.log(ok ? 'List sent to watch (' + state.items.length + ' tasks)'
                   : 'Could not send the list; will retry when the watch app opens');
    if (sendAgain) {
      sendAgain = false;
      sendList();
    }
  }

  function sendNext() {
    if (index >= messages.length) {
      finish(true);
      return;
    }
    Pebble.sendAppMessage(messages[index], function() {
      index++;
      triesLeft = SEND_RETRIES;
      sendNext();
    }, function() {
      triesLeft--;
      if (triesLeft > 0) {
        sendNext();
      } else {
        finish(false);
      }
    });
  }

  sendNext();
}

// ---------------------------------------------------------------------------
// Messages between the watch and the phone
// ---------------------------------------------------------------------------

// The phone side has started (this happens when the watch app opens).
// Say hello so the watch reports its version and any completed tasks.
Pebble.addEventListener('ready', function() {
  awaitingHello = true;
  Pebble.sendAppMessage({ JS_READY: 1 }, function() {}, function() {
    console.log('Could not say hello to the watch');
  });
});

// The watch reports: "I have version V, and these tasks of it are done."
Pebble.addEventListener('appmessage', function(e) {
  var payload = e.payload || {};
  if (payload.WATCH_VERSION === undefined) {
    return;
  }
  var state = loadState();
  var watchVersion = payload.WATCH_VERSION;
  var changed = false;
  var isHelloReply = awaitingHello;
  awaitingHello = false;

  // Tick off completed tasks, but only if they belong to the current list.
  if (watchVersion === state.version && payload.DONE_IDS) {
    String(payload.DONE_IDS).split(',').forEach(function(part) {
      var id = parseInt(part, 10);
      if (!isNaN(id) && state.items[id] && !state.items[id].done) {
        state.items[id].done = true;
        changed = true;
      }
    });
  }

  // Nothing has ever been saved on this phone: leave the watch's list alone.
  if (state.version === 0) {
    return;
  }

  var remaining = remainingTexts(state);
  var hasRoom = remaining.length - state.overflow.length < MAX_TASKS;
  if (isHelloReply && state.overflow.length > 0 && hasRoom) {
    // Tasks beyond the first 100 were waiting on the phone, and there is room
    // now: build a new list that includes them. This is only done when the
    // watch app opens, not after every completed task, so a list is never
    // replaced underneath you while you are ticking things off.
    rebuildState(state, remaining);
    saveState(state);
    sendList();
  } else {
    if (changed) {
      saveState(state);
    }
    if (watchVersion !== state.version) {
      // The watch has a different list (for example it missed a Save).
      sendList();
    }
  }
});

// ---------------------------------------------------------------------------
// The settings page
// ---------------------------------------------------------------------------

// The gear icon was tapped: fill the box with the tasks still to do and show
// the page.
Pebble.addEventListener('showConfiguration', function() {
  clay.setSettings('TASKS', remainingTexts(loadState()).join('\n'));
  Pebble.openURL(clay.generateUrl());
});

// The page was closed. If Save was pressed, e.response holds the box's text.
Pebble.addEventListener('webviewclosed', function(e) {
  if (!e || !e.response) {
    return;  // closed without saving
  }
  var settings;
  try {
    settings = clay.getSettings(e.response, false);
  } catch (error) {
    console.log('Could not read the settings page: ' + error);
    return;
  }
  var boxText = settings.TASKS && settings.TASKS.value;

  var state = loadState();
  rebuildState(state, parseTasks(boxText));
  saveState(state);
  sendList();
});
