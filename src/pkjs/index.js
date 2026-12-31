'use strict';

var STORAGE_KEY = 'events_watchface_config_v1';

// Watch-side settings (sent over AppMessage).
var WATCH_KEYS = {
  CFG_THEME_MODE: 0,
  CFG_DARK_START: 20,
  CFG_LIGHT_START: 7,
  CFG_FONT_SIZE: 1,
  CFG_VIBRATE_BT: 1,
  CFG_AUTO_MARQUEE: 0,
  CFG_SLIDE_ANIM: 1,
  CFG_TIME_MODE: 0,
  CFG_TIME_INTERVAL: 1,
  CFG_ENABLE_TIME: 0,
  CFG_ENABLE_QUIET: 1,
  CFG_ENABLE_BT: 1,
  CFG_ENABLE_BATT: 0,
  CFG_ENABLE_FOCUS: 0,
  CFG_ENABLE_HEALTH: 1
};

// Phone-side Pebble 2.0+ Plugin Preview toggles (stay in localStorage;
// pushed events arrive on the watch via EVENT_TEXT / EVENT_COLOR).
var PLUGIN_KEYS = {
  PLG_MUSIC: 1,
  PLG_PHONE_STATE: 1,
  PLG_CALENDAR: 0
};

// Matches EventColor enum in src/c/event_log.h
var COLOR = {
  DEFAULT: 0,
  TIME: 1,
  GOOD: 2,
  WARN: 3,
  ALERT: 4,
  INFO: 5,
  MUTED: 6,
  ACCENT: 7
};

function mergeDefaults(target, defaults, source) {
  var key;
  for (key in defaults) {
    if (defaults.hasOwnProperty(key)) {
      target[key] = (source && source[key] !== undefined) ? source[key] : defaults[key];
    }
  }
  return target;
}

function loadSettings() {
  var parsed = null;
  try {
    var raw = localStorage.getItem(STORAGE_KEY);
    if (raw) {
      parsed = JSON.parse(raw);
    }
  } catch (e) {
    console.log('Failed to load settings: ' + e);
  }
  var out = {};
  mergeDefaults(out, WATCH_KEYS, parsed);
  mergeDefaults(out, PLUGIN_KEYS, parsed);
  return out;
}

function saveSettings(settings) {
  try {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(settings));
  } catch (e) {
    console.log('Failed to save settings: ' + e);
  }
}

function pickWatchSettings(settings) {
  var out = {};
  var key;
  for (key in WATCH_KEYS) {
    if (WATCH_KEYS.hasOwnProperty(key) && settings[key] !== undefined) {
      out[key] = settings[key];
    }
  }
  return out;
}

/**
 * Push a custom event line to the watch.
 */
function pushEvent(text, color) {
  var line = String(text || '').trim();
  if (!line) {
    return;
  }
  var payload = {
    EVENT_TEXT: line
  };
  if (typeof color === 'number') {
    payload.EVENT_COLOR = color;
  }
  Pebble.sendAppMessage(
    payload,
    function () {},
    function (err) {
      console.log('pushEvent failed: ' + JSON.stringify(err));
    }
  );
}

/******************* Pebble 2.0+ Plugin Consumer *********************/

var activeSubs = {};
var lastValues = {};

function unwrapValue(v, depth) {
  if (v === undefined || v === null || depth > 4) {
    return null;
  }
  if (typeof v === 'string' || typeof v === 'number' || typeof v === 'boolean') {
    return String(v);
  }
  if (typeof v !== 'object') {
    return null;
  }

  // Prefer human-readable text shapes first, then numeric.
  var preferred = ['shortText', 'longText', 'text', 'displayText', 'stringValue', 'formatted', 'label', 'value'];
  for (var i = 0; i < preferred.length; i++) {
    var k = preferred[i];
    if (v[k] !== undefined && v[k] !== null) {
      var res = unwrapValue(v[k], depth + 1);
      if (res !== null) {
        return res;
      }
    }
  }
  if (v.numericValue !== undefined && v.numericValue !== null) {
    return (v.unit ? (v.numericValue + String(v.unit)) : String(v.numericValue));
  }

  // Last resort: inspect nested object fields.
  var keys = Object.keys(v);
  for (var j = 0; j < keys.length; j++) {
    var child = v[keys[j]];
    if (child && typeof child === 'object') {
      var nested = unwrapValue(child, depth + 1);
      if (nested !== null) {
        return nested;
      }
    }
  }
  return null;
}

function propValue(inst, name) {
  if (!inst) {
    return null;
  }
  var props = inst.properties || inst;
  if (props[name] === undefined || props[name] === null) {
    return null;
  }
  return unwrapValue(props[name], 0);
}

function firstProp(inst, names) {
  for (var i = 0; i < names.length; i++) {
    var v = propValue(inst, names[i]);
    if (v !== null && String(v).trim() !== '') {
      return String(v).trim();
    }
  }
  return null;
}

var PLUGIN_SOURCES = [
  {
    key: 'PLG_MUSIC',
    category: 'music',
    item: 'track',
    color: COLOR.ACCENT,
    format: function (inst) {
      var title = firstProp(inst, ['title', 'track', 'name']);
      var artist = firstProp(inst, ['artist', 'subtitle']);
      if (!title) {
        return null;
      }
      return artist ? ('mus ' + title + ' - ' + artist) : ('mus ' + title);
    }
  },
  {
    key: 'PLG_PHONE_STATE',
    category: 'phone',
    item: 'phone_state',
    properties: ['battery_level'],
    color: COLOR.INFO,
    format: function (inst) {
      var level = firstProp(inst, ['battery_level']);
      if (level === null) {
        return null;
      }
      return level.indexOf('%') >= 0 ? ('phn ' + level) : ('phn ' + level + '%');
    }
  },
  {
    key: 'PLG_CALENDAR',
    category: 'calendar',
    item: 'event',
    color: COLOR.WARN,
    format: function (inst) {
      var title = firstProp(inst, ['title', 'name', 'summary']);
      return title ? ('cal ' + title) : null;
    }
  }
];

function stopPluginSub(sourceKey) {
  var sub = activeSubs[sourceKey];
  if (sub) {
    if (typeof sub.unsubscribe === 'function') {
      try {
        sub.unsubscribe();
      } catch (e) {
        console.log('Failed to unsubscribe ' + sourceKey + ': ' + e);
      }
    }
    delete activeSubs[sourceKey];
  }
}

function syncPluginSubscriptions(settings) {
  if (typeof Pebble.subscribeToSource !== 'function') {
    // Older Pebble mobile app or emulator without plugin preview host.
    return;
  }

  PLUGIN_SOURCES.forEach(function (src) {
    if (!settings[src.key]) {
      stopPluginSub(src.key);
      return;
    }
    if (activeSubs[src.key]) {
      return;
    }

    var opts = {
      category: src.category,
      item: src.item,
      onData: function (envelope) {
        if (!envelope || !envelope.instances || !envelope.instances.length) {
          return;
        }
        var line = src.format(envelope.instances[0]);
        if (!line || line === lastValues[src.key]) {
          return;
        }
        lastValues[src.key] = line;
        pushEvent(line, src.color);
      },
      onError: function (err) {
        console.log('Plugin ' + src.category + '/' + src.item + ' error: ' + err);
      }
    };
    if (src.properties) {
      opts.properties = src.properties;
    }

    try {
      activeSubs[src.key] = Pebble.subscribeToSource(opts);
    } catch (e) {
      console.log('subscribeToSource failed for ' + src.category + '/' + src.item + ': ' + e);
    }
  });
}

/************************* Configuration UI **************************/

function checkboxRow(id, label, checked) {
  return '<label>' + label + ' <input type="checkbox" id="' + id + '"' + (checked ? ' checked' : '') + '></label>';
}

function hourOptions(selected) {
  var out = '';
  for (var h = 0; h < 24; h++) {
    var label = (h < 10 ? '0' : '') + h + ':00';
    out += '<option value="' + h + '"' + (selected === h ? ' selected' : '') + '>' + label + '</option>';
  }
  return out;
}

function buildConfigUrl(settings) {
  var hasPlugins = (typeof Pebble.subscribeToSource === 'function');
  var html = [
    '<!DOCTYPE html><html><head><meta charset="utf-8">',
    '<meta name="viewport" content="width=device-width,initial-scale=1">',
    '<title>Tail Settings</title>',
    '<style>',
    'body{font-family:sans-serif;background:#111;color:#eee;padding:16px;margin:0;}',
    'h1{font-size:20px;margin:0 0 12px;}',
    'h2{font-size:14px;text-transform:uppercase;color:#999;margin:18px 0 8px;}',
    'label{display:flex;justify-content:space-between;align-items:center;padding:10px 0;border-bottom:1px solid #222;}',
    '.note{font-size:12px;color:#888;margin:4px 0 8px;}',
    '.hidden{display:none;}',
    'select{background:#222;color:#eee;border:1px solid #444;padding:6px;border-radius:4px;}',
    'button{margin-top:20px;width:100%;padding:12px;font-size:16px;background:#3aa0ff;color:#fff;border:0;border-radius:6px;}',
    '</style></head><body>',
    '<h1>Tail</h1>',
    '<h2>Display</h2>',
    '<label>Theme <select id="CFG_THEME_MODE">',
    '<option value="0"' + (settings.CFG_THEME_MODE === 0 ? ' selected' : '') + '>Dark</option>',
    '<option value="1"' + (settings.CFG_THEME_MODE === 1 ? ' selected' : '') + '>Light</option>',
    '<option value="2"' + (settings.CFG_THEME_MODE === 2 ? ' selected' : '') + '>Auto (schedule)</option>',
    '</select></label>',
    '<label id="ROW_DARK_START">Dark starts (Auto) <select id="CFG_DARK_START">' + hourOptions(settings.CFG_DARK_START) + '</select></label>',
    '<label id="ROW_LIGHT_START">Light starts (Auto) <select id="CFG_LIGHT_START">' + hourOptions(settings.CFG_LIGHT_START) + '</select></label>',
    '<label>Text size <select id="CFG_FONT_SIZE">',
    '<option value="0"' + (settings.CFG_FONT_SIZE === 0 ? ' selected' : '') + '>Small (Lucida 12)</option>',
    '<option value="1"' + (settings.CFG_FONT_SIZE === 1 ? ' selected' : '') + '>Normal (Lucida 15)</option>',
    '<option value="2"' + (settings.CFG_FONT_SIZE === 2 ? ' selected' : '') + '>Large (Gothic 18)</option>',
    '<option value="3"' + (settings.CFG_FONT_SIZE === 3 ? ' selected' : '') + '>XL (Gothic 24)</option>',
    '</select></label>',
    '<label>Time format <select id="CFG_TIME_MODE">',
    '<option value="0"' + (settings.CFG_TIME_MODE === 0 ? ' selected' : '') + '>Follow watch</option>',
    '<option value="1"' + (settings.CFG_TIME_MODE === 1 ? ' selected' : '') + '>12-hour</option>',
    '<option value="2"' + (settings.CFG_TIME_MODE === 2 ? ' selected' : '') + '>24-hour</option>',
    '</select></label>',
    '<label id="ROW_TIME_INTERVAL">Time log interval <select id="CFG_TIME_INTERVAL">',
    '<option value="1"' + (settings.CFG_TIME_INTERVAL === 1 ? ' selected' : '') + '>Every 1 min</option>',
    '<option value="5"' + (settings.CFG_TIME_INTERVAL === 5 ? ' selected' : '') + '>Every 5 min</option>',
    '<option value="15"' + (settings.CFG_TIME_INTERVAL === 15 ? ' selected' : '') + '>Every 15 min</option>',
    '<option value="30"' + (settings.CFG_TIME_INTERVAL === 30 ? ' selected' : '') + '>Every 30 min</option>',
    '</select></label>',
    checkboxRow('CFG_VIBRATE_BT', 'Vibrate on Bluetooth change', settings.CFG_VIBRATE_BT),
    checkboxRow('CFG_AUTO_MARQUEE', 'Auto-scroll long line on open', settings.CFG_AUTO_MARQUEE),
    checkboxRow('CFG_SLIDE_ANIM', 'Slide animation for new events', settings.CFG_SLIDE_ANIM),
    '<h2>On-Watch Sources</h2>',
    checkboxRow('CFG_ENABLE_TIME', 'Time', settings.CFG_ENABLE_TIME),
    checkboxRow('CFG_ENABLE_QUIET', 'Quiet Time', settings.CFG_ENABLE_QUIET),
    checkboxRow('CFG_ENABLE_BT', 'Bluetooth', settings.CFG_ENABLE_BT),
    checkboxRow('CFG_ENABLE_BATT', 'Battery', settings.CFG_ENABLE_BATT),
    checkboxRow('CFG_ENABLE_FOCUS', 'App Focus', settings.CFG_ENABLE_FOCUS),
    checkboxRow('CFG_ENABLE_HEALTH', 'Health (step milestones)', settings.CFG_ENABLE_HEALTH),
    '<h2>Pebble Plugins (Phone 2.0+)</h2>',
    hasPlugins ? '' : '<p class="note">Not supported by this Pebble app version.</p>',
    checkboxRow('PLG_MUSIC', 'Music (music/track)', settings.PLG_MUSIC),
    checkboxRow('PLG_PHONE_STATE', 'Phone battery (phone/phone_state)', settings.PLG_PHONE_STATE),
    checkboxRow('PLG_CALENDAR', 'Calendar (calendar/event)', settings.PLG_CALENDAR),
    '<button id="save">Save</button>',
    '<script>',
    'function syncRows(){',
    'var isAuto=document.getElementById("CFG_THEME_MODE").value==="2";',
    'document.getElementById("ROW_DARK_START").classList.toggle("hidden",!isAuto);',
    'document.getElementById("ROW_LIGHT_START").classList.toggle("hidden",!isAuto);',
    'var timeOn=document.getElementById("CFG_ENABLE_TIME").checked;',
    'document.getElementById("ROW_TIME_INTERVAL").classList.toggle("hidden",!timeOn);',
    '}',
    'document.getElementById("CFG_THEME_MODE").addEventListener("change",syncRows);',
    'document.getElementById("CFG_ENABLE_TIME").addEventListener("change",syncRows);',
    'syncRows();',
    'document.getElementById("save").addEventListener("click",function(){',
    'var ids=["CFG_VIBRATE_BT","CFG_AUTO_MARQUEE","CFG_SLIDE_ANIM","CFG_ENABLE_TIME","CFG_ENABLE_QUIET","CFG_ENABLE_BT","CFG_ENABLE_BATT","CFG_ENABLE_FOCUS","CFG_ENABLE_HEALTH","PLG_MUSIC","PLG_PHONE_STATE","PLG_CALENDAR"];',
    'var cfg={};',
    'for(var i=0;i<ids.length;i++){cfg[ids[i]]=document.getElementById(ids[i]).checked?1:0;}',
    'cfg.CFG_THEME_MODE=parseInt(document.getElementById("CFG_THEME_MODE").value,10);',
    'cfg.CFG_DARK_START=parseInt(document.getElementById("CFG_DARK_START").value,10);',
    'cfg.CFG_LIGHT_START=parseInt(document.getElementById("CFG_LIGHT_START").value,10);',
    'cfg.CFG_FONT_SIZE=parseInt(document.getElementById("CFG_FONT_SIZE").value,10);',
    'cfg.CFG_TIME_MODE=parseInt(document.getElementById("CFG_TIME_MODE").value,10);',
    'cfg.CFG_TIME_INTERVAL=parseInt(document.getElementById("CFG_TIME_INTERVAL").value,10);',
    'var m=location.search.match(/[?&]return_to=([^&]+)/);',
    'var returnTo=m?decodeURIComponent(m[1]):"pebblejs://close#";',
    'document.location=returnTo+encodeURIComponent(JSON.stringify(cfg));',
    '});',
    '</script></body></html>'
  ].join('');
  return 'data:text/html;charset=utf-8,' + encodeURIComponent(html);
}

/************************* Lifecycle *********************************/

Pebble.addEventListener('ready', function () {
  syncPluginSubscriptions(loadSettings());
});

Pebble.addEventListener('showConfiguration', function () {
  Pebble.openURL(buildConfigUrl(loadSettings()));
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!e || !e.response) {
    return;
  }
  try {
    var updated = JSON.parse(decodeURIComponent(e.response));
    var current = loadSettings();
    mergeDefaults(current, WATCH_KEYS, updated);
    mergeDefaults(current, PLUGIN_KEYS, updated);
    saveSettings(current);

    syncPluginSubscriptions(current);

    Pebble.sendAppMessage(
      pickWatchSettings(current),
      function () {},
      function (err) {
        console.log('Failed to send config: ' + JSON.stringify(err));
      }
    );
  } catch (err) {
    console.log('Failed to parse config response: ' + err);
  }
});
