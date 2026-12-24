/*
Copyright (C) 2026 ItsJokerZz

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.
*/

(function (g) {
  if (g.__nexhen)
    return;

  var NX = g.__nexhen = {};
  var hasOwn = Object.prototype.hasOwnProperty;
  var access = null;
  var react = null;
  var watches = [];
  var loadsHooked = false;
  var handlers = [];
  var elementsHooked = false;
  var TRACE_LINE = 380;
  var TRACE_REPEAT = 3;
  var TRACE_EVERY = 50;
  var TRACE_LIMIT = 4000;

  NX.log = function (scope, text) {
    try {
      if (g.console && g.console.log)
        g.console.log("[nexHEN] " + scope + " " + text);
    } catch (e) {}
  };

  NX.trace = function (scope, text) {
    text = String(text);

    if (text.length <= TRACE_LINE) {
      NX.log(scope, text);
      return;
    }

    var parts = Math.ceil(text.length / TRACE_LINE);

    for (var p = 0; p < parts; p++)
      NX.log(scope, "[" + (p + 1) + "/" + parts + "] " +
                        text.substr(p * TRACE_LINE, TRACE_LINE));
  };

  NX.tracer = function (scope) {
    var seen = {};
    var total = 0;

    return function (key, text) {
      var state = seen[key] || (seen[key] = {count: 0, last: null});

      state.count++;

      if (total >= TRACE_LIMIT ||
          (text === state.last && state.count > TRACE_REPEAT &&
           state.count % TRACE_EVERY !== 0))
        return;

      total++;
      state.last = text;
      NX.trace(scope, text + (state.count > 1 ? " (#" + state.count + ")" : "") +
                          (total === TRACE_LIMIT ? " (trace limit reached)" : ""));
    };
  };

  NX.show = function (value, max) {
    var text = null;

    max = max || 300;

    try {
      text = JSON.stringify(value, function (key, item) {
        if (typeof item === "function")
          return "<function>";

        if (typeof item === "string" && item.length > max)
          return item.substring(0, max) + "...";

        return item;
      });
    } catch (e) {}

    if (typeof text !== "string") {
      try {
        text = value && typeof value === "object"
                   ? "{" + NX.names(value).slice(0, 16).join(",") + "}"
                   : String(value);
      } catch (e) {
        text = "<unreadable>";
      }
    }

    return text.length > max
               ? text.substring(0, max) + "...(" + text.length + " chars)"
               : text;
  };

  NX.args = function (list) {
    var out = [];

    for (var i = 0; i < list.length; i++)
      out.push(NX.show(list[i], 120));

    return out.join("; ");
  };

  NX.summary = function (folders) {
    var out = [];

    for (var i = 0; i < folders.length; i++) {
      var titles = Array.prototype.slice.call(folders[i].titles);

      out.push(folders[i].name + "[" + titles.length + ": " +
               titles.slice(0, 6).join(",") + (titles.length > 6 ? ",..." : "") +
               "]" + (folders[i].icon ? "" : " (no icon)"));
    }

    return folders.length + " folder(s)" +
           (out.length ? ": " + out.join(" ") : "");
  };

  NX.names = function (object) {
    try {
      return Object.getOwnPropertyNames(object);
    } catch (e) {
      var out = [];

      try {
        for (var k in object)
          out.push(k);
      } catch (inner) {}

      return out;
    }
  };

  NX.has = function (object, name) {
    try {
      return hasOwn.call(object, name);
    } catch (e) {
      return false;
    }
  };

  NX.copy = function (source) {
    var out = {};

    for (var k in source)
      out[k] = source[k];

    return out;
  };

  function haulNames() {
    var names = ["__haul_application"];

    try {
      var keys = Object.getOwnPropertyNames(g);

      for (var i = 0; i < keys.length; i++)
        if (keys[i].indexOf("__haul_") === 0 && names.indexOf(keys[i]) < 0)
          names.push(keys[i]);
    } catch (e) {}

    return names;
  }

  function seedHaul() {
    var names = haulNames();

    for (var n = 0; n < names.length; n++) {
      var haul = g[names[n]];

      if (!haul || typeof haul.l !== "function")
        continue;

      var load = haul.l;
      var found = null;

      for (var s = 0; s < 5 && !found; s++) {
        try {
          load(s, function (module, exports, require) {
            found = require;
          });
        } catch (e) {}
      }

      if (found && found.c)
        return {kind: "haul", haul: haul, require: found, cache: found.c};
    }

    return null;
  }

  NX.access = function () {
    if (access)
      return access;

    var captured = g.__nexhenRequire;

    if (captured && captured.c)
      access = {kind: "webpack", require: captured, cache: captured.c};
    else
      access = seedHaul() || {kind: null};

    describeAccess(captured);

    return access;
  };

  function describeAccess(captured) {
    var text = "module access " + (access.kind || "none") + ", capture " +
               (g.__nexhenCapture || "not run") + ", engine " +
               (typeof g.HermesInternal === "undefined" ? "not Hermes" : "Hermes") +
               ", captured require " + typeof captured + ", haul " +
               typeof g.__haul_application + " (" + haulNames().join(",") +
               "), base_dll " + typeof g.base_dll;

    if (access.kind) {
      var ids = NX.names(access.cache);
      var ready = 0;
      var entry = ids.length ? access.cache[ids[0]] : null;

      for (var i = 0; i < ids.length; i++)
        if (access.cache[ids[i]] && access.cache[ids[i]].l)
          ready++;

      text += "; " + ids.length + " module(s) in the cache, " + ready +
              " marked loaded, entry keys " +
              (entry ? NX.names(entry).join(",") : "none") + ", " +
              (access.require.m ? NX.names(access.require.m).length : 0) +
              " defined";
    }

    NX.trace("core", text);
  }

  function loaded(cache, id, any) {
    var entry = cache[id];
    var exported = entry && (any || entry.l) && entry.exports;

    if (!exported || (typeof exported !== "object" && typeof exported !== "function"))
      return null;

    return exported;
  }

  function inspect(id) {
    var exported = loaded(access.cache, id, false);

    if (!exported)
      return;

    for (var w = 0; w < watches.length; w++) {
      var watch = watches[w];

      if (watch.seen[id] || !NX.has(exported, watch.name))
        continue;

      watch.seen[id] = true;
      watch.matched.push(id);
      NX.trace("core", "watch " + watch.name + " matched module " + id +
                           ", " + typeof exported[watch.name] + ", " +
                           NX.names(exported).length + " export(s)");

      try {
        watch.callback(exported, id);
      } catch (e) {
        NX.log("core", "watch " + watch.name + " failed in module " + id + ": " + e);
      }
    }
  }

  function scan() {
    var ids = NX.names(access.cache);

    for (var i = 0; i < ids.length; i++)
      inspect(ids[i]);
  }

  function hookLoads() {
    if (loadsHooked || access.kind !== "haul")
      return;

    loadsHooked = true;

    var load = access.haul.l;

    access.haul.l = function (id) {
      var result = load.apply(this, arguments);

      inspect(id);

      return result;
    };
  }

  NX.modules = function (test, dll) {
    var out = [];
    var a = NX.access();
    var cache = dll ? g.base_dll && g.base_dll.c : a.kind && a.cache;

    if (!cache)
      return out;

    var ids = NX.names(cache);

    for (var i = 0; i < ids.length; i++) {
      var exported = loaded(cache, ids[i], dll);

      try {
        if (exported && test(exported, ids[i]))
          out.push({id: ids[i], exports: exported});
      } catch (e) {}
    }

    return out;
  };

  NX.watch = function (name, callback) {
    var a = NX.access();

    if (!a.kind)
      return false;

    watches.push({name: name, callback: callback, seen: {}, matched: []});
    scan();
    hookLoads();

    return true;
  };

  NX.watching = function () {
    var out = [];
    var ids = access && access.kind ? NX.names(access.cache) : [];

    for (var w = 0; w < watches.length; w++) {
      var watch = watches[w];
      var late = [];

      for (var i = 0; i < ids.length; i++) {
        var exported = loaded(access.cache, ids[i], false);

        if (exported && !watch.seen[ids[i]] && NX.has(exported, watch.name))
          late.push(ids[i]);
      }

      out.push(watch.name + "=" +
               (watch.matched.length ? watch.matched.join(",") : "none") +
               (late.length ? " (in " + late.join(",") +
                                  " too, loaded later and not patched)"
                            : ""));
    }

    return ids.length + " module(s) in the cache, load hook " +
           (loadsHooked ? "on" : "off") + "; " + out.join("; ");
  };

  function isReact(ex) {
    return ex && typeof ex.createElement === "function" &&
           typeof ex.useState === "function" && typeof ex.memo === "function";
  }

  NX.react = function (hints) {
    if (react)
      return react;

    var a = NX.access();
    var candidates = [];

    try {
      if (a.kind)
        candidates.push(a.require(2));
    } catch (e) {}

    var dll = g.base_dll;
    var cache = dll && dll.c;
    var ids = cache ? NX.names(cache) : [];

    for (var i = 0; i < ids.length; i++)
      candidates.push(cache[ids[i]] && cache[ids[i]].exports);

    var source = "";

    for (var c = 0; c < candidates.length && !react; c++)
      if (isReact(candidates[c])) {
        react = candidates[c];
        source = "candidate " + c + " of " + candidates.length;
      }

    for (var h = 0; hints && h < hints.length && !react; h++)
      try {
        if (typeof dll === "function" && isReact(dll(hints[h]))) {
          react = dll(hints[h]);
          source = "hint " + hints[h];
        }
      } catch (e) {}

    NX.trace("core", "React " + (react ? "found as " + source
                                       : "missing among " + candidates.length +
                                             " candidate(s), base_dll " +
                                             typeof dll));

    return react;
  };

  NX.dllExport = function (name) {
    var dll = g.base_dll;
    var cache = dll && dll.c;
    var ids = cache ? NX.names(cache) : [];

    for (var i = 0; i < ids.length; i++) {
      var ex = cache[ids[i]] && cache[ids[i]].exports;

      if (ex && NX.has(ex, name))
        return ex;
    }

    return null;
  };

  NX.DROP = {};

  var MENU_LISTS = ["contextItems", "items", "globalItems", "gameCtaItems"];

  NX.withoutMenuItems = function (props, ids) {
    var next = null;

    for (var i = 0; i < MENU_LISTS.length; i++) {
      var list = props[MENU_LISTS[i]];

      if (!Array.isArray(list))
        continue;

      var kept = list.filter(function (item) {
        return !(item && typeof item === "object" &&
                 (ids[item.id] || ids[item.key]));
      });

      if (kept.length === list.length)
        continue;

      next = next || NX.copy(props);
      next[MENU_LISTS[i]] = kept;
    }

    return next;
  };

  var elementTrace = NX.tracer("core");

  function wrapElement(original) {
    var wrapper = function (type, props) {
      var next = props;

      if (props && typeof props === "object")
        for (var h = 0; h < handlers.length; h++) {
          var out = null;

          try {
            out = handlers[h](type, next);
          } catch (e) {
            elementTrace("handler|" + h,
                         "element handler " + h + " failed: " + e +
                             (e && e.stack
                                  ? " at " + String(e.stack).substring(0, 200)
                                  : ""));
          }

          if (out === NX.DROP)
            return null;

          if (out)
            next = out;
        }

      if (next === props)
        return original.apply(this, arguments);

      var args = Array.prototype.slice.call(arguments);

      args[1] = next;

      return original.apply(this, args);
    };

    wrapper.nexhen = true;

    return wrapper;
  }

  function hookElements() {
    if (elementsHooked)
      return true;

    var dll = g.base_dll;
    var cache = dll && dll.c;
    var ids = cache ? NX.names(cache) : [];
    var wrapped = 0;

    for (var i = 0; i < ids.length; i++) {
      var ex = cache[ids[i]] && cache[ids[i]].exports;

      if (!ex || typeof ex.jsx !== "function" || typeof ex.jsxs !== "function")
        continue;

      ["jsx", "jsxs"].forEach(function (which) {
        if (ex[which].nexhen)
          return;

        ex[which] = wrapElement(ex[which]);
        wrapped += ex[which].nexhen ? 1 : 0;
      });
    }

    elementsHooked = wrapped > 0;

    NX.log("core", "elements hooked in " + wrapped + " place(s), " +
                       ids.length + " base_dll module(s), base_dll " +
                       typeof dll);

    return elementsHooked;
  }

  NX.elements = function (handler) {
    handlers.push(handler);

    return hookElements();
  };
})(typeof globalThis !== "undefined" ? globalThis : this);
