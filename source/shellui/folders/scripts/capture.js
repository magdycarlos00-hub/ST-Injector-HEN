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
  function say(text) {
    g.__nexhenCapture = text;

    try {
      if (g.console && g.console.log)
        g.console.log("[nexHEN] require " + text);
      else if (typeof g.nativeLoggingHook === "function")
        g.nativeLoggingHook("[nexHEN] require " + text, 1);
    } catch (e) {}
  }

  var hermes = typeof g.HermesInternal !== "undefined";

  if (g.__nexhenRequire || g.__nexhenCapturing) {
    say("capture skipped, " +
        (g.__nexhenRequire ? "require already held" : "already capturing"));
    return;
  }

  var proto = g.Function && g.Function.prototype;
  var original = proto && proto.call;
  var limit = 4000;
  var calls = 0;
  var uncached = "";

  if (typeof original !== "function") {
    say("capture impossible, Function.prototype.call is " + typeof original);
    return;
  }

  function release(reason) {
    g.__nexhenCapturing = false;

    if (proto.call === hook)
      proto.call = original;

    say(reason + " after " + calls + " call(s)");
  }

  function hook() {
    calls++;

    if (!hermes && typeof g.__haul_application !== "undefined") {
      release("not needed, the bundle is haul,");
      return original.apply(this, arguments);
    }

    if (arguments.length === 4) {
      var module = arguments[1];
      var exports = arguments[2];
      var require = arguments[3];

      if (typeof require === "function" && module &&
          typeof module === "object" && module.exports === exports) {
        if (require.c && require.m) {
          g.__nexhenRequire = require;
          release("captured");
        } else if (!uncached) {
          uncached = "require without " + (require.c ? "" : "c") +
                     (require.c || require.m ? "" : " and ") +
                     (require.m ? "" : "m") + " seen, ";
        }
      }
    }

    if (calls >= limit && g.__nexhenCapturing)
      release((uncached || "") + "gave up");

    return original.apply(this, arguments);
  }

  g.__nexhenCapturing = true;
  proto.call = hook;

  if (proto.call !== hook) {
    g.__nexhenCapturing = false;
    say("could not replace Function.prototype.call");
  } else {
    say("capture armed on " + (hermes ? "Hermes" : "a non-Hermes engine") +
        ", console " + typeof g.console + ", logging hook " +
        typeof g.nativeLoggingHook);
  }
})(typeof globalThis !== "undefined" ? globalThis : this);
