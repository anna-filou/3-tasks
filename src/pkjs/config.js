// The settings page, described for Clay (Pebble's official settings kit).
//
// Clay turns this list into the page you see in the Pebble phone app. Every
// piece here is a stock Clay piece except "textarea", the multi-line box,
// which Clay does not include. That one is defined in textarea.js.

module.exports = [
  {
    type: 'heading',
    defaultValue: '3 Tasks'
  },
  {
    type: 'text',
    // The span and the &nbsp; (a space that never breaks) only stop the last
    // line from ending with one word on its own; the text looks the same.
    defaultValue:
      '<span style="display: block; text-wrap: pretty">' +
      'One task per line. The first three show on your watch. ' +
      'Complete one and it disappears, and the next task in line ' +
      'takes its&nbsp;place.' +
      '</span>'
  },
  {
    type: 'text',
    // The note about the 100-task limit (see MAX_TASKS in index.js).
    defaultValue:
      '<span style="display: block; text-wrap: pretty">' +
      'Add as many tasks as you like. The watch gets the first 100 each ' +
      'time it&nbsp;syncs.' +
      '</span>'
  },
  {
    type: 'section',
    items: [
      {
        type: 'textarea',
        messageKey: 'TASKS',
        label: 'Tasks',
        defaultValue: '',
        rows: 12
      }
    ]
  },
  {
    type: 'submit',
    defaultValue: 'Save'
  }
];
