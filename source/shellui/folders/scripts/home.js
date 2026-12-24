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
  var NX = g.__nexhen;
  var FOLDER_PREFIX = "nexhen-folder-";
  var LABEL_DIGITS = 9;
  var SPACE = "game";
  var SPACES = ["game", "media"];
  var HIDDEN = {NPXS40047: true, NPXS40056: true};
  var LIBRARY_TITLES = {game: "NPXS40071", media: "NPXS40139"};
  var LIBRARY_SCHEME = "pslibraryhub:";
  var LIBRARY_HUB = "pslibraryhub:main?space=";
  var FOLDER_PARAM = "nexhenFolder=";
  var SYNC_TAG = "[nexHEN] folders sync ";
  var SYNC_INTERVAL = 500;
  var SYNC_DELAY = 1500;
  var HAUL = {list: 33, image: 552, viewer: 501, space: 818, select: 95,
              key: "experiencesBySpaceIdState"};
  var REFOCUS_DELAY = 500;
  var NUDGE_DELAY = 2000;
  var WATCH_REPORT = 5000;
  var WEBPACK = {list: 46, atom: 7};
  var LABEL_RETRY = 1000;
  var LABEL_TRIES = 10;
  var LIST_TRIES = 15;
  var TILE_LIMIT = 14;
  var LIST_RETRY_DELAY = 1000;
  var LABEL_BACK = {
    backgroundColor: "rgba(16, 16, 16, 0.8)",
    borderRadius: 6,
    paddingHorizontal: 10,
    paddingVertical: 2
  };
  var LABEL_BOX = {
    position: "absolute",
    left: -244,
    top: 68,
    width: 288,
    alignItems: "center"
  };
  var LABEL_SIZE = 24;

  function log(text) {
    if (NX)
      NX.log("folders", text);
  }

  if (!NX) {
    return;
  }

  var trace = NX.tracer("folders home");
  var access = NX.access();

  if (!access.kind) {
    log("no module access, skipped");
    return;
  }

  function readFolders(saved) {
    var out = [];

    if (saved && typeof saved.length === "number")
      for (var f = 0; f < saved.length; f++)
        if (saved[f] && typeof saved[f].name === "string" && saved[f].titles &&
            typeof saved[f].titles.length === "number")
          out.push({name: saved[f].name, titles: saved[f].titles,
                    icon: typeof saved[f].icon === "string" ? saved[f].icon : ""});

    return out;
  }

  var folders = readFolders(g.__nexhenFolders);
  var instance = g.__nexhenInstance || 0;
  var version = g.__nexhenFoldersVersion || 0;
  var versionAtom = null;
  var setters = [];
  var listPatched = false;
  var imagePatched = false;
  var optionsPatched = false;
  var rowLogged = {};
  var libraryHubs = {};
  var tiles = {};
  var seen = {};
  var bumpTimer = null;
  var foldedLists = {};
  var hubFocus = null;
  var lastFocus = null;
  var viewerPatched = false;
  var spacePatched = false;
  var focusDefault = null;
  var selectPatched = false;
  var wantedFocus = null;
  var resetVertical = null;
  var homeNudged = false;
  var hiddenFirst = {};

  log("starting on " + access.kind + ", instance " + instance + ", version " +
      version);
  trace("folders", NX.summary(folders));

  function isFolder(id) {
    return typeof id === "string" && id.indexOf(FOLDER_PREFIX) === 0;
  }

  function hide(list) {
    var out = null;

    for (var i = 0; i < list.length; i++)
      if (list[i] && HIDDEN[list[i].titleId]) {
        if (!out)
          out = list.slice(0, i);
      } else if (out) {
        out.push(list[i]);
      }

    return out || list;
  }

  function scheduleBump() {
    if (bumpTimer || typeof g.setTimeout !== "function")
      return;

    bumpTimer = g.setTimeout(function () {
      bumpTimer = null;

      for (var i = 0; i < setters.length; i++) {
        try {
          setters[i](bump);
        } catch (e) {
          log("row refresh failed: " + e);
        }
      }
    }, 0);
  }

  function remember(list, space) {
    var known = seen[space] || (seen[space] = {});
    var added = false;
    var fresh = [];

    for (var i = 0; i < list.length; i++)
      if (list[i] && !isFolder(list[i].id) &&
          typeof list[i].titleId === "string" && !known[list[i].titleId]) {
        known[list[i].titleId] = true;
        fresh.push(list[i].titleId);
        added = true;
      }

    if (fresh.length)
      NX.log("folders", "spaces " + space + " " + fresh.join(","));

    if (added && space !== SPACE)
      scheduleBump();
  }

  function onlyElsewhere(folder, space) {
    var titles = folder.titles;
    var elsewhere = false;

    if (space !== SPACE || !seen.media)
      return false;

    for (var i = 0; i < titles.length; i++) {
      if (seen.game && seen.game[titles[i]])
        return false;

      if (seen.media[titles[i]])
        elsewhere = true;
    }

    return elsewhere;
  }

  function describe(list) {
    var out = [];

    for (var i = 0; i < list.length; i++)
      out.push(list[i].titleId + " " + list[i].experienceName);

    return out.join(" | ");
  }

  function findLibraryHub(list, space) {
    var hub = LIBRARY_HUB + space;
    var tile = "missing";

    for (var i = 0; i < list.length; i++)
      if (list[i].titleId === LIBRARY_TITLES[space]) {
        tile = "at " + i + " with hub " + NX.show(list[i].hubUri, 200) +
               ", link " + NX.show(list[i].linkUri, 200);

        if (typeof list[i].hubUri === "string" &&
            list[i].hubUri.indexOf(LIBRARY_SCHEME) === 0)
          hub = list[i].hubUri;
      }

    trace("library|" + space,
          "library tile " + LIBRARY_TITLES[space] + " in the " + space +
              " row: " + tile);

    if (hub !== (libraryHubs[space] || LIBRARY_HUB + space))
      log("library hub " + hub);

    libraryHubs[space] = hub;
  }

  function folderHub(index, space) {
    var base = libraryHubs[space] || LIBRARY_HUB + space;
    var join = base.indexOf("?") === -1 ? "?" : "&";

    return base + join + "nexhenFolder=" +
           encodeURIComponent(folders[index].name) + "&nexhenTitles=" +
           folders[index].titles.join(",");
  }

  function folderTile(index, members, template, space) {
    var hub = folderHub(index, space);
    var count = members.length || folders[index].titles.length;
    var icon = folders[index].icon;
    var key = [template.id, count, hub, icon].join("|");
    var slot = space + index;
    var cached = tiles[slot];

    if (cached && cached.key === key &&
        (!members.length || cached.member === template))
      return cached.tile;

    var tile = NX.copy(template);

    tile.id = FOLDER_PREFIX + (space === SPACE ? "" : space + "-") + index;
    tile.experienceName = folders[index].name;
    tile.iconPath = {uri: icon};
    tile.hubUri = hub;
    tile.linkUri = null;

    if (!members.length && folders[index].titles.length)
      tile.titleId = folders[index].titles[0];

    trace("tile|" + slot,
          "folder tile " + tile.id + " '" + tile.experienceName + "' with " +
              members.length + " member(s) in the row, copied from " +
              template.titleId + " (hub " + NX.show(template.hubUri, 120) +
              ", link " + NX.show(template.linkUri, 120) + "), icon " +
              NX.show(icon, 120) + ", opens " + hub + ", tile keys " +
              NX.names(tile).join(","));

    tiles[slot] = {key: key, member: template, tile: tile};

    return tile;
  }

  function templateTile(list) {
    for (var i = 0; i < list.length; i++)
      if (list[i] && !isFolder(list[i].id))
        return list[i];

    return null;
  }

  function fold(source, space) {
    for (var i = 0; source && i < source.length; i++) {
      if (!source[i]) {
        delete foldedLists[space];
        return source;
      }
    }

    var out = foldList(source, space);

    if (out && out.length) {
      foldedLists[space] = out;

      if (space === SPACE)
        nudgeHome();
    } else {
      delete foldedLists[space];
    }

    return out;
  }

  function nudgeHome() {
    if (homeNudged || access.kind === "haul" ||
        typeof g.setTimeout !== "function")
      return;

    homeNudged = true;
    g.setTimeout(function () {
      if (lastFocus) {
        log("home already focused, no nudge needed");
        return;
      }

      if (!focusDefault) {
        log("home nudge skipped, space focus unavailable");
        return;
      }

      try {
        focusDefault(SPACE);
        log("home nudged to the " + SPACE + " space");
      } catch (e) {
        log("nudging the home failed: " + e);
      }
    }, NUDGE_DELAY);
  }

  function patchHubViewer(exports) {
    var original = exports && exports.useHubViewer;

    if (original && original.nexhen)
      return true;

    if (typeof original !== "function")
      return false;

    var Recoil = null;
    var position = null;
    var visibility = null;

    try {
      Recoil = access.require(4);
      position = access.require(42).default;
      visibility = access.require(517).default;
    } catch (e) {
      log("vertical position atoms unavailable: " + e);
    }

    var wrapped = function () {
      var result = original.apply(this, arguments);

      if (Recoil && typeof Recoil.useRecoilCallback === "function" &&
          position && visibility)
        resetVertical = Recoil.useRecoilCallback(function (store) {
          return function () {
            store.set(position, "home");
            store.set(visibility, "visible");
          };
        }, []);

      if (result && typeof result.onFocus === "function") {
        var focus = result.onFocus;

        if (!focus.nexhenTracked)
          focus.nexhenTracked = function (event) {
            if (event && event.item && event.index !== -1)
              lastFocus = event;

            return focus.apply(this, arguments);
          };

        hubFocus = focus;
        result.onFocus = focus.nexhenTracked;
      }

      return result;
    };

    wrapped.nexhen = true;
    exports.useHubViewer = wrapped;

    if (exports.useHubViewer !== wrapped)
      log("hub viewer export could not be replaced");

    return true;
  }

  function experienceTitle(id, list) {
    if (Array.isArray(list))
      for (var i = 0; i < list.length; i++)
        if (list[i] && list[i].id === id && typeof list[i].titleId === "string")
          return list[i].titleId;

    var match = typeof id === "string" && /[A-Z]{4}[0-9]{5}/.exec(id);

    return match ? match[0] : "";
  }

  function folderHolding(titleId, experiences) {
    for (var i = 0; i < experiences.length; i++) {
      var id = experiences[i] && experiences[i].id;

      if (!isFolder(id))
        continue;

      var index = parseInt(id.replace(/^.*[^0-9]/, ""), 10);
      var folder = folders[index];

      if (folder && folder.titles.indexOf(titleId) !== -1)
        return id;
    }

    return "";
  }

  function foldedSelection(args) {
    var experiences = args.experiences;

    if (!Array.isArray(experiences) || !folders.length)
      return "";

    var present = {};

    for (var i = 0; i < experiences.length; i++)
      if (experiences[i])
        present[experiences[i].id] = true;

    var wanted = [args.selectedExperienceId, args.fallbackId];

    for (var w = 0; w < wanted.length; w++) {
      var id = wanted[w];

      if (!id || present[id])
        continue;

      var titleId = experienceTitle(id, args.prevExperiences);
      var folder = titleId && folderHolding(titleId, experiences);

      if (folder) {
        trace("select|" + id,
              "focus for " + id + " moved to its folder " + folder);
        return folder;
      }
    }

    return "";
  }

  function shiftedFallback(args) {
    var experiences = args.experiences;

    if (args.prevExperiences !== undefined || !Array.isArray(experiences) ||
        experiences.length < 2 || !experiences[0] || !experiences[1] ||
        args.fallbackId !== experiences[1].id)
      return null;

    for (var space in hiddenFirst) {
      var row = foldedLists[space];

      if (hiddenFirst[space] && row && row[0] &&
          row[0].id === experiences[0].id) {
        var out = NX.copy(args);

        out.fallbackId = experiences[0].id;
        trace("fallback|" + space, "default focus in " + space +
                                       " moved to the first tile " +
                                       experiences[0].id);

        return out;
      }
    }

    return null;
  }

  function patchSelectedExperience(exports) {
    var original = exports && exports.findSelectedExperienceId;

    if (original && original.nexhen)
      return true;

    if (typeof original !== "function")
      return false;

    var wrapped = function (args) {
      var id = wantedFocus;

      if (id && args && Array.isArray(args.experiences)) {
        wantedFocus = null;

        for (var i = 0; i < args.experiences.length; i++)
          if (args.experiences[i] && args.experiences[i].id === id) {
            log("space focus moved to new folder " + id);
            return id;
          }

        log("new folder " + id + " is not in the experiences yet");
      }

      var folded = args && foldedSelection(args);

      if (folded)
        return folded;

      var shifted = args && shiftedFallback(args);

      if (shifted) {
        var call = Array.prototype.slice.call(arguments);

        call[0] = shifted;

        return original.apply(this, call);
      }

      return original.apply(this, arguments);
    };

    wrapped.nexhen = true;

    try {
      Object.defineProperty(exports, "findSelectedExperienceId",
                            {value: wrapped, configurable: true,
                             writable: true, enumerable: true});
    } catch (e) {
      exports.findSelectedExperienceId = wrapped;
    }

    return exports.findSelectedExperienceId === wrapped;
  }

  function patchSpaceFocus(exports) {
    var original = exports && exports.useSpaceFocus;

    if (original && original.nexhen)
      return true;

    if (typeof original !== "function")
      return false;

    var wrapped = function () {
      var result = original.apply(this, arguments);

      if (result && typeof result.focusSpaceDefaultPosition === "function")
        focusDefault = result.focusSpaceDefaultPosition;

      return result;
    };

    wrapped.nexhen = true;
    exports.useSpaceFocus = wrapped;

    if (exports.useSpaceFocus !== wrapped)
      log("space focus export could not be replaced");

    return true;
  }

  function snapshotIds() {
    var out = {};

    for (var space in foldedLists) {
      out[space] = {};

      for (var i = 0; i < foldedLists[space].length; i++)
        out[space][foldedLists[space][i].id] = true;
    }

    return out;
  }

  function createdFolder(before) {
    for (var s in foldedLists)
      for (var i = 0; i < foldedLists[s].length; i++) {
        var id = foldedLists[s][i].id;

        if (isFolder(id) &&!(before[s] && before[s][id]))
          return {space: s, id: id};
      }

    return null;
  }

  function restoreSpace(space, created) {
    if (!focusDefault) {
      log("space focus unavailable");
      return;
    }

    try {
      if (created) {
        wantedFocus = created.id;
        space = created.space;
      }

      focusDefault(space);
      log("space focus restored for " + space);
    } catch (e) {
      log("restoring the space focus failed: " + e);
    }
  }

  function refocusHub(before) {
    if (resetVertical) {
      try {
        resetVertical();
        log("home layout reset");
      } catch (e) {
        log("resetting the home layout failed: " + e);
      }
    }

    if (!hubFocus || !lastFocus || !lastFocus.item)
      return;

    var previous = lastFocus;
    var space = SPACE;

    for (var s in before)
      if (before[s][previous.item.id])
        space = s;

    var created = createdFolder(before);

    restoreSpace(space, created);

    if (created)
      return;

    var list = foldedLists[space];

    if (!list || !list.length)
      return;

    var index = list.findIndex(function(tile) {
      return tile && tile.id === previous.item.id;
    });
    if (index < 0)
      index = Math.max(0, Math.min(previous.index, list.length - 1));
    var item = list[index];

    if (!item || (item === previous.item && index === previous.index))
      return;

    log("focus moved from " + previous.item.id + " to " + item.id +
        " at tile " + index);

    lastFocus = {item: item, index: index};

    try {
      hubFocus({item: item, index: index});
    } catch (e) {
      log("refocusing the hub failed: " + e);
    }
  }

  var tileLimit = 0;

  function homeTileLimit() {
    if (tileLimit)
      return tileLimit;

    var found = NX.modules(function (exports) {
      return typeof exports.DEFAULT_MAX_TILES === "number" &&
             exports.DEFAULT_MAX_TILES > 0;
    });

    tileLimit = found.length ? found[0].exports.DEFAULT_MAX_TILES : TILE_LIMIT;
    log("home row holds " + tileLimit + " tile(s)" +
        (found.length ? " (module " + found[0].id + ")" : " (default)"));

    return tileLimit;
  }

  var surplus = {};

  function folderTitleCount() {
    var count = 0;

    for (var i = 0; i < folders.length; i++)
      count += folders[i].titles.length;

    return count;
  }

  function widenLoader(loader) {
    var loadMany = loader.loadMany;

    loader.loadMany = function (keys) {
      var extra = folderTitleCount();

      if (!extra || !Array.isArray(keys)) {
        surplus = {};
        return loadMany.apply(this, arguments);
      }

      var asked = {};
      var wider = [];

      for (var i = 0; i < keys.length; i++) {
        var key = keys[i];

        if (!key || typeof key.maxTiles !== "number") {
          wider.push(key);
          continue;
        }

        var copy = NX.copy(key);

        copy.maxTiles = key.maxTiles + extra;
        asked[key.id] = key.maxTiles;
        wider.push(copy);
      }

      return loadMany.call(this, wider).then(function (lists) {
        var counts = {};

        for (var j = 0; j < wider.length; j++) {
          var id = wider[j] && wider[j].id;

          if (asked.hasOwnProperty(id) && Array.isArray(lists[j]))
            counts[id] = Math.max(0, lists[j].length - asked[id]);
        }

        surplus = counts;
        trace("widen", "asked for " + extra + " more tile(s) so titles " +
                           "past the row can take the place of folder " +
                           "members, got " + NX.show(counts, 80));

        return lists;
      });
    };
  }

  function patchLoader(exports) {
    var original = exports && exports.default;

    if (typeof original !== "function")
      return false;

    if (original.nexhen)
      return true;

    var make = function () {
      var loader = original.apply(this, arguments);

      if (loader && typeof loader.loadMany === "function")
        widenLoader(loader);

      return loader;
    };

    make.nexhen = true;
    exports.default = make;

    return exports.default === make;
  }

  function fitRow(out, space, limit) {
    var dropped = [];

    for (var r = out.length - 1; out.length > limit && r >= 0; r--)
      if (!isFolder(out[r].id) && out[r].titleId !== LIBRARY_TITLES[space])
        dropped.push(out.splice(r, 1)[0].titleId);

    for (var f = out.length - 1; out.length > limit && f >= 0; f--)
      if (isFolder(out[f].id))
        dropped.push(out.splice(f, 1)[0].experienceName);

    if (dropped.length)
      trace("fit|" + space, space + " row kept to " + limit +
                                " tile(s), left out " + dropped.join(","));

    return out;
  }

  function foldList(source, space) {
    if (!source || !source.length)
      return source;

    var list = hide(source);

    hiddenFirst[space] = !!(source[0] && HIDDEN[source[0].titleId]);

    remember(list, space);

    if (!folders.length) {
      trace("fold|" + space, space + " row: " + list.length +
                                 " tile(s), no folders saved");
      return list;
    }

    if (!rowLogged[space]) {
      rowLogged[space] = true;
      log(space + " row " + describe(list));
    }

    findLibraryHub(list, space);

    var owner = {};

    for (var i = 0; i < folders.length; i++)
      for (var t = 0; t < folders[i].titles.length; t++)
        if (!owner.hasOwnProperty(folders[i].titles[t]))
          owner[folders[i].titles[t]] = i;

    var members = [];
    var out = [];

    for (var m = 0; m < folders.length; m++)
      members.push([]);

    for (var j = 0; j < list.length; j++) {
      var item = list[j];

      if (isFolder(item.id))
        continue;

      if (item.titleId === LIBRARY_TITLES[space] ||
          !owner.hasOwnProperty(item.titleId)) {
        out.push(item);
        continue;
      }

      var index = owner[item.titleId];

      if (!members[index].length)
        out.push(index);

      members[index].push(item);
    }

    var template = templateTile(list);

    if (!template) {
      trace("fold|" + space, space + " row: " + list.length +
                                 " tile(s), none to copy a folder tile from");
      return list;
    }

    for (var p = 0; p < folders.length; p++)
      if (!members[p].length && space === SPACE &&
          !onlyElsewhere(folders[p], space))
        out.push(p);

    for (var k = 0; k < out.length; k++)
      if (typeof out[k] === "number")
        out[k] = folderTile(out[k], members[out[k]],
                            members[out[k]].length ? members[out[k]][0]
                                                   : template,
                            space);

    var library = -1;

    for (var l = 0; l < out.length; l++)
      if (out[l] && out[l].titleId === LIBRARY_TITLES[space]) {
        library = l;
        break;
      }

    if (library !== -1) {
      var before = out.slice(0, library);
      var after = [];

      for (var a = library + 1; a < out.length; a++)
        if (isFolder(out[a].id))
          before.push(out[a]);
        else
          after.push(out[a]);

      out = before.concat([out[library]], after);
    }

    out = fitRow(out, space,
                 Math.max(homeTileLimit(),
                          source.length - (surplus[space] || 0)));
    library = -1;

    for (var c = 0; c < out.length; c++)
      if (out[c].titleId === LIBRARY_TITLES[space]) {
        library = c;
        break;
      }

    var sizes = [];
    var made = 0;

    for (var q = 0; q < folders.length; q++)
      sizes.push(folders[q].name + ":" + members[q].length);

    for (var n = 0; n < out.length; n++)
      if (isFolder(out[n].id))
        made++;

    trace("fold|" + space,
          space + " row: " + source.length + " tile(s) in, " +
              (source.length - list.length) + " hidden, " + made +
              " folder tile(s), " + out.length + " out [" + sizes.join(", ") +
              "], library tile " + (library === -1 ? "missing" : "at " + library));

    return out;
  }

  function patchListRecoil(exports) {
    var original = exports && exports.default;

    if (original && original.nexhen)
      return true;

    if (typeof original !== "function")
      return false;

    var probe = original({spaceId: SPACE});

    if (!probe || String(probe.key).indexOf(HAUL.key) !== 0) {
      log("module " + HAUL.list + " is not the tile list, skipped");
      return false;
    }

    var Recoil = access.require(4);

    if (!Recoil || typeof Recoil.atom !== "function" ||
        typeof Recoil.selectorFamily !== "function")
      return false;

    versionAtom = Recoil.atom({
      key: "nexhenFoldersVersion",
      default: 0,
      effects_UNSTABLE: [function (effect) {
        setters.push(effect.setSelf);
      }]
    });

    var family = Recoil.selectorFamily({
      key: "nexhenExperiencesBySpaceId",
      get: function (param) {
        return function (state) {
          var list = state.get(original(param));

          if (!param || SPACES.indexOf(param.spaceId) === -1)
            return list;

          state.get(versionAtom);

          return fold(list, param.spaceId);
        };
      },
      set: function (param) {
        return function (state, value) {
          state.set(original(param), value);
        };
      }
    });

    family.nexhen = true;
    exports.default = family;

    if (exports.default !== family)
      log("module " + HAUL.list + " default export could not be replaced");

    return true;
  }

  function patchListJotai(exports, jotai, id) {
    var original = exports && exports.default;

    if (original && original.nexhen)
      return true;

    if (typeof original !== "function") {
      log("module " + id + " has no default function, skipped");
      return false;
    }

    var probe = original(SPACE);

    if (!jotai || typeof jotai.atom !== "function" || !probe ||
        !Array.isArray(probe.init) || typeof probe.write !== "function") {
      log("module " + id + " is not the tile list, skipped: atom maker " +
          typeof (jotai && jotai.atom) + ", probe " +
          (probe && typeof probe === "object" ? NX.names(probe).join(",")
                                              : NX.show(probe, 80)));
      return false;
    }

    versionAtom = jotai.atom(0);
    versionAtom.onMount = function (setAtom) {
      setters.push(setAtom);

      return function () {
        var at = setters.indexOf(setAtom);

        if (at !== -1)
          setters.splice(at, 1);
      };
    };

    var derived = {};
    var family = function (param) {
      trace("family|" + NX.show(param, 60),
            "tile list asked for " + NX.show(param, 60));

      if (SPACES.indexOf(param) === -1)
        return original(param);

      if (!derived[param]) {
        var source = original(param);

        derived[param] = jotai.atom(function (get) {
          get(versionAtom);

          var list = get(source);

          if (!Array.isArray(list))
            trace("list|" + param, param + " list is not an array: " +
                                       NX.show(list, 120));

          return Array.isArray(list) ? fold(list, param) : list;
        }, function (get, set, update) {
          set(source, update);
        });
      }

      return derived[param];
    };

    for (var k in original)
      family[k] = original[k];

    family.nexhen = true;
    exports.default = family;

    if (exports.default !== family)
      log("module " + id + " default export could not be replaced");

    return true;
  }

  function folderLabel(testID) {
    var tail = testID.substring(("experience-switcher-" + FOLDER_PREFIX).length);
    var dash = tail.lastIndexOf("-");
    var number = parseInt(dash === -1 ? tail : tail.substring(dash + 1), 10);
    var text = String((isNaN(number) ? 0 : number) + 1);

    while (text.length < LABEL_DIGITS)
      text = "0" + text;

    return text;
  }

  var labelStyled = false;
  var labelStyle = null;
  var labelDrawn = false;
  var labelGate = null;
  var labelFades = [];

  function isNative(exports) {
    return NX.has(exports, "Text") && NX.has(exports, "View") &&
           NX.has(exports, "StyleSheet") && NX.has(exports, "Animated");
  }

  function isLabelSwitch(exports) {
    return exports.default && exports.default.key === "showTitleId";
  }

  function labelFor(experience) {
    if (typeof experience.id === "string" &&
        experience.id.indexOf(FOLDER_PREFIX) === 0)
      return folderLabel("experience-switcher-" + experience.id);

    return typeof experience.titleId === "string" ? experience.titleId : "";
  }

  function homeFade(native, styles) {
    for (var i = 0; i < labelFades.length; i++)
      if (labelFades[i].styles === styles)
        return labelFades[i].fade;

    var fade = null;

    try {
      var flat = native.StyleSheet.flatten(styles.translateTitle);
      var source = flat.transform[0].translateX._parent;

      if (source && typeof source.interpolate === "function")
        fade = {opacity: source.interpolate({inputRange: [0, 1],
                                             outputRange: [1, 0],
                                             extrapolate: "clamp"})};
    } catch (e) {}

    labelFades.push({styles: styles, fade: fade});
    log("title ID label " + (fade ? "fades" : "stays") + " when the hub opens");

    return fade;
  }

  function labelText(id) {
    var versions = g.__nexhenVersions;

    return versions && typeof versions[id] === "string"
               ? id + "  v" + versions[id] : id;
  }

  function labelGateFor(React, native) {
    if (labelGate)
      return labelGate;

    var recoil = access.require(4);
    var found = NX.modules(isLabelSwitch);

    if (!recoil || typeof recoil.useRecoilValueLoadable !== "function" ||
        !found.length)
      return null;

    var shown = found[0].exports.default;
    var sizes = (access.require(5) || {}).FontSizePS;
    var text = {
      color: "#ffffff",
      fontSize: sizes && typeof sizes.SizeSmall === "number" ? sizes.SizeSmall
                                                             : LABEL_SIZE,
      fontWeight: "bold",
      textAlign: "center"
    };

    log("title ID label font size " + text.fontSize);

    labelGate = function (props) {
      var state = recoil.useRecoilValueLoadable(shown);

      if (state.state !== "hasValue" || !state.contents)
        return null;

      if (!labelDrawn) {
        labelDrawn = true;
        log("title ID drawn under the focused tile, first " + props.id);
      }

      return React.createElement(
          native.View, {style: LABEL_BACK},
          React.createElement(native.Text,
                              {numberOfLines: 1, style: text},
                              labelText(props.id)));
    };

    return labelGate;
  }

  function stripLabel(React, create, props, made) {
    var native = access.require(1);
    var id = labelFor(props.experience);

    if (!native || !isNative(native) || !id)
      return made;

    var Gate = labelGateFor(React, native);

    if (!Gate)
      return made;

    var key = made && made.key !== null && made.key !== undefined
                  ? made.key : "nexhen-" + props.index;

    return create(
        React.Fragment, {key: key}, made,
        create(native.Animated.View,
               {pointerEvents: "none",
                style: [LABEL_BOX, props.animatedStyles["fadeIn" + props.index]]},
               create(native.Animated.View,
                      {style: homeFade(native, props.animatedStyles)},
                      create(Gate, {id: id}))));
  }

  function untagged(props) {
    var experience = props && props.experience;

    if (!props.animatedStyles || !experience || !isFolder(experience.id) ||
        !experience.titleId)
      return null;

    var next = NX.copy(props);

    next.experience = NX.copy(experience);
    next.experience.titleId = "";
    trace("untagged", "folder titles drawn without a platform tag");

    return next;
  }

  function plateLabels() {
    var React = access.require(2);
    var create = React && React.createElement;

    if (typeof create !== "function")
      return false;

    if (create.nexhenLabel)
      return true;

    var wrapped = function (type, props) {
      if (props && labelStyle && props.style === labelStyle)
        return null;

      var plain = props && untagged(props);
      var args = arguments;

      if (plain) {
        args = Array.prototype.slice.call(arguments);
        args[1] = plain;
        props = plain;
      }

      var made = create.apply(this, args);

      if (!props || !props.animatedStyles || !props.experience ||
          typeof props.index !== "number")
        return made;

      try {
        return stripLabel(React, create, props, made);
      } catch (e) {
        log("title ID label failed: " + e);

        return made;
      }
    };

    wrapped.nexhenLabel = true;

    try {
      React.createElement = wrapped;

      if (React.default && React.default.createElement === create)
        React.default.createElement = wrapped;
    } catch (e) {}

    return React.createElement === wrapped;
  }

  function isTileStyle(exports) {
    var styles = exports.default;

    return styles && typeof styles === "object" &&
           NX.has(styles, "titleId") && NX.has(styles, "imageWrapper") &&
           NX.has(styles, "image");
  }

  function styleLabel() {
    if (labelStyled)
      return true;

    var found = NX.modules(isTileStyle);

    for (var i = 0; i < found.length; i++) {
      var styles = found[i].exports.default;

      if (access.haul) {
        labelStyle = styles.titleId;
        labelStyled = plateLabels();
        log(labelStyled ? "title ID label moved under the tile, module " +
                              found[i].id
                        : "title ID label could not hook elements");

        continue;
      }

      try {
        styles.titleId = [styles.titleId, LABEL_BACK];
      } catch (e) {}

      if (styles.titleId && styles.titleId[1] === LABEL_BACK) {
        labelStyled = true;
        log("title ID background added in module " + found[i].id);
      } else {
        log("title ID style in module " + found[i].id +
            " could not be replaced");
      }
    }

    return labelStyled;
  }

  function styleLabelLater(left) {
    if (styleLabel())
      return;

    if (left <= 0 || typeof g.setTimeout !== "function") {
      log("title ID style not found, labels keep no background");
      return;
    }

    g.setTimeout(function () {
      styleLabelLater(left - 1);
    }, LABEL_RETRY);
  }

  function patchImage(exports) {
    var Original = exports && exports.default;

    if (Original && Original.nexhen)
      return true;

    if (!Original)
      return false;

    var React = access.require(2);
    var folderTest = "experience-switcher-" + FOLDER_PREFIX;
    var Wrapped = React.memo(function (props) {
      if (typeof props.testID !== "string" ||
          props.testID.indexOf(folderTest) !== 0)
        return React.createElement(Original, props);

      var next = NX.copy(props);

      next.titleId = folderLabel(props.testID);

      return React.createElement(Original, next);
    });

    Wrapped.nexhen = true;
    exports.default = Wrapped;

    if (exports.default !== Wrapped)
      log("tile image export could not be replaced");

    return true;
  }

  var HIDDEN_MENU = {MENU_ID_ADD_TO_PLAYLIST_MENU: true};

  function labelElement(type, props) {
    var plain = untagged(props);

    if (plain)
      return plain;

    var trimmed = NX.withoutMenuItems(props, HIDDEN_MENU);

    if (trimmed) {
      trace("gamelist", "removed Add to Game List from an options menu");
      return trimmed;
    }

    var id = props.testID;

    if (typeof id !== "string" ||
        id.indexOf("experience-switcher-" + FOLDER_PREFIX) !== 0 ||
        props.titleId === folderLabel(id))
      return null;

    var next = NX.copy(props);

    next.titleId = folderLabel(id);

    return next;
  }

  function patchOptions(exports) {
    var original = exports && exports.useTileOptionsMenu;

    if (original && original.nexhen)
      return true;

    if (typeof original !== "function")
      return false;

    var wrapped = function (options) {
      var result = original.apply(this, arguments);
      var hub = options && options.hubUri;

      if (!result || typeof result.onOptionsKeyDown !== "function" ||
          typeof hub !== "string" || hub.indexOf(FOLDER_PARAM) === -1)
        return result;

      var out = NX.copy(result);
      var press = result.onOptionsKeyDown;

      out.onOptionsKeyDown = function () {
        log("options " + options.titleId);

        return press.apply(this, arguments);
      };

      return out;
    };

    wrapped.nexhen = true;
    exports.useTileOptionsMenu = wrapped;

    if (exports.useTileOptionsMenu !== wrapped)
      log("tile options export could not be replaced");

    return true;
  }

  function startHaul() {
    var load = access.haul.l;

    function apply(id) {
      var entry = access.cache[id];

      if (!entry || !entry.l)
        return;

      try {
        if (id === HAUL.list && !listPatched) {
          listPatched = patchListRecoil(entry.exports);
          log("tile list " + (listPatched ? "patched" : "not patched"));
        }

        if (id === HAUL.image && listPatched && !imagePatched) {
          imagePatched = patchImage(entry.exports);
          log("tile image " + (imagePatched ? "patched" : "not patched"));
        }

        if (id === HAUL.viewer && !viewerPatched) {
          viewerPatched = patchHubViewer(entry.exports);
          log("hub viewer " + (viewerPatched ? "patched" : "not patched"));
        }

        if (id === HAUL.select && !selectPatched) {
          selectPatched = patchSelectedExperience(entry.exports);
          log("selected experience " +
              (selectPatched ? "patched" : "not patched"));
        }

        if (id === HAUL.space && !spacePatched) {
          spacePatched = patchSpaceFocus(entry.exports);
          log("space focus " + (spacePatched ? "patched" : "not patched"));
        }
      } catch (e) {
        log("patching module " + id + " failed: " + e);
      }
    }

    function applyAll() {
      apply(HAUL.list);
      apply(HAUL.image);
      apply(HAUL.viewer);
      apply(HAUL.space);
      apply(HAUL.select);
    }

    function discoverLater(tries) {
      if (listPatched || !tries || typeof g.setTimeout !== "function")
        return;

      g.setTimeout(function () {
        if (listPatched)
          return;

        try {
          listPatched = discoverList();
        } catch (e) {
          log("looking for the tile list failed: " + e);
        }

        if (!listPatched) {
          discoverLater(tries - 1);
          return;
        }

        log("tile list patched");
        imagePatched = imagePatched || NX.elements(labelElement);
        log("tile image " + (imagePatched ? "patched" : "not patched"));
        styleLabelLater(LABEL_TRIES);
      }, LIST_RETRY_DELAY);
    }

    access.haul.l = function (id) {
      var result = load.apply(this, arguments);

      if (id === HAUL.list || id === HAUL.image || id === HAUL.viewer ||
          id === HAUL.space || id === HAUL.select)
        applyAll();

      if (id === HAUL.image)
        styleLabel();

      return result;
    };

    applyAll();
    styleLabel();
    discoverLater(LIST_TRIES);
  }

  function requireQuiet(id) {
    try {
      return access.require(id);
    } catch (e) {
      return null;
    }
  }

  function describeModule(id) {
    try {
      var exported = requireQuiet(id);

      if (!exported)
        return "module " + id + " is missing";

      var names = NX.names(exported);

      return "module " + id + " exports " + names.length + " name(s) " +
             names.slice(0, 8).join(",") + ", default is " +
             typeof exported.default;
    } catch (e) {
      return "module " + id + " is unreadable: " + e;
    }
  }

  function isAtomFamily(exports) {
    var family = exports.default;

    return typeof family === "function" &&
           typeof family.remove === "function" &&
           typeof family.setShouldRemove === "function";
  }

  function isListFamily(exports) {
    if (!isAtomFamily(exports))
      return false;

    var probe = exports.default(SPACE);

    return !!probe && Array.isArray(probe.init) &&
           typeof probe.write === "function";
  }

  function isJotai(exports) {
    return typeof exports.atom === "function" &&
           typeof exports.Provider !== "undefined";
  }

  function discoverList() {
    var jotai = NX.modules(isJotai);

    if (!jotai.length)
      jotai = NX.modules(isJotai, true);

    var families = NX.modules(isAtomFamily);
    var lists = NX.modules(isListFamily);
    var ids = [];

    for (var i = 0; i < lists.length; i++)
      ids.push(lists[i].id);

    log("modules scanned: " + families.length + " atom families, " +
        lists.length + " list families (" + ids.join(",") + "), jotai " +
        (jotai.length ? "in module " + jotai[0].id : "missing"));

    if (lists.length !== 1 || !jotai.length)
      return false;

    log("tile list found in module " + lists[0].id);

    return patchListJotai(lists[0].exports, jotai[0].exports, lists[0].id);
  }

  function startWebpack() {
    try {
      listPatched = patchListJotai(requireQuiet(WEBPACK.list),
                                   requireQuiet(WEBPACK.atom), WEBPACK.list);
    } catch (e) {
      log("patching module " + WEBPACK.list + " failed: " + e);
    }

    if (!listPatched) {
      log(describeModule(WEBPACK.list));

      try {
        listPatched = discoverList();
      } catch (e) {
        log("looking for the tile list failed: " + e);
      }
    }

    log("tile list " + (listPatched ? "patched" : "not patched"));

    imagePatched = NX.elements(labelElement);
    log("tile image " + (imagePatched ? "patched" : "not patched"));
    styleLabelLater(LABEL_TRIES);
  }

  NX.watch("useTileOptionsMenu", function (exports, id) {
    try {
      optionsPatched = patchOptions(exports) || optionsPatched;
      log("tile options " + (optionsPatched ? "patched" : "not patched") +
          " in module " + id);
    } catch (e) {
      log("patching tile options failed: " + e);
    }
  });

  NX.watch("BROKEN_HUB_URI", function (exports, id) {
    try {
      log("tile fetch " + (patchLoader(exports) ? "widened" : "not widened") +
          " in module " + id);
    } catch (e) {
      log("widening the tile fetch failed: " + e);
    }
  });

  NX.watch("useHubViewer", function (exports, id) {
    try {
      viewerPatched = patchHubViewer(exports) || viewerPatched;
      log("hub viewer " + (viewerPatched ? "patched" : "not patched") +
          " in module " + id);
    } catch (e) {
      log("patching the hub viewer failed: " + e);
    }
  });

  NX.watch("findSelectedExperienceId", function (exports, id) {
    try {
      selectPatched = patchSelectedExperience(exports) || selectPatched;
      log("selected experience " + (selectPatched ? "patched" : "not patched") +
          " in module " + id);
    } catch (e) {
      log("patching the selected experience failed: " + e);
    }
  });

  NX.watch("useSpaceFocus", function (exports, id) {
    try {
      spacePatched = patchSpaceFocus(exports) || spacePatched;
      log("space focus " + (spacePatched ? "patched" : "not patched") +
          " in module " + id);
    } catch (e) {
      log("patching the space focus failed: " + e);
    }
  });

  if (access.kind === "haul")
    startHaul();
  else
    startWebpack();

  function bump(value) {
    return value + 1;
  }

  var syncTimer = null;
  var syncSaved = null;
  var syncNext = 0;

  function applySync() {
    syncTimer = null;

    var before = snapshotIds();

    folders = readFolders(syncSaved);
    tiles = {};
    version = syncNext;
    trace("sync", "applying version " + syncNext + ": " + NX.summary(folders));

    for (var i = 0; i < setters.length; i++) {
      try {
        setters[i](bump);
      } catch (e) {
        log("refresh after sync failed: " + e);
      }
    }

    if (typeof g.setTimeout === "function")
      g.setTimeout(function () {
        refocusHub(before);
      }, REFOCUS_DELAY);

    log("synced version " + syncNext + ", " + folders.length + " folder(s), " +
        setters.length + " row(s) refreshed");
  }

  g.__nexhenFoldersSync = function (saved, next) {
    trace("asked",
          "version " + next + " arrived with " +
              (saved && typeof saved.length === "number" ? saved.length
                                                         : NX.show(saved, 60)) +
              " folder(s), timer " + (syncTimer ? "running" : "idle"));
    syncSaved = saved;
    syncNext = next;
    version = next;

    if (typeof g.setTimeout !== "function") {
      applySync();
      return;
    }

    if (!syncTimer)
      syncTimer = g.setTimeout(applySync, SYNC_DELAY);
  };

  if (instance && typeof g.setInterval === "function")
    g.setInterval(function () {
      if (g.console && g.console.log)
        g.console.log(SYNC_TAG + instance + " " + version);
    }, SYNC_INTERVAL);

  log("ready on " + access.kind + ", list " +
      (listPatched ? "patched" : access.kind === "haul" ? "waiting" : "missed") +
      ", image " +
      (imagePatched ? "patched" : "waiting") + ", options " +
      (optionsPatched ? "patched" : "waiting") + ", " + folders.length +
      " saved folder(s)");
  trace("watching", "watching at start: " + NX.watching());

  if (typeof g.setTimeout === "function")
    g.setTimeout(function () {
      trace("watching", "watching after " + WATCH_REPORT + " ms: " +
                            NX.watching() + "; list " + listPatched +
                            ", image " + imagePatched + ", options " +
                            optionsPatched + ", viewer " + viewerPatched +
                            ", space focus " + spacePatched + ", " +
                            setters.length + " row setter(s)");
    }, WATCH_REPORT);
})(typeof globalThis !== "undefined" ? globalThis : this);
