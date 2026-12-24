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
  var ACCESSOR_MODULE = 556;
  var CONCEPT_MODULE = 553;
  var HUB_CONTEXT_MODULE = 71;
  var PAGE = 1024;
  var HAUL_REACT = "ivGQtwpr";
  var HAUL_REACT_NATIVE_PS = "COfhp+aU";
  var LABELS = ["msgid_console_storage_num", "msgid_extended_storage_num"];
  var TITLE_LABELS = ["msgid_game_library", "msgid_app_library"];
  var SYNC_TAG = "[nexHEN] folders sync ";
  var SYNC_INTERVAL = 500;
  var ICON_TABLE = "tbl_iconinfo";
  var CONCEPT_TABLE = "tbl_concepticoninfo";
  var HUB_BASE = "pslibraryhub:main?space=";
  var LAUNCH_URI = "psgm:play?id=";
  var STORE_HUB = "psgamehub:";
  var TITLE_ID = /^[A-Z]{4}[0-9]{5}$/;
  var TILE_ID = /^library-tile-(.*)-(col[0-9]+-row[0-9]+)$/;
  var LABEL_DIGITS = 9;
  var LABEL_ROOM = 36;
  var FOLDER_ID = /^NEXF([0-9]{5})$/;
  var LABEL_BOX = {
    position: "absolute",
    top: "100%",
    left: 0,
    right: 0,
    marginTop: 6,
    zIndex: 10,
    alignItems: "center"
  };
  var LABEL_TEXT = {
    color: "#ffffff",
    fontSize: 24,
    fontWeight: "bold",
    textAlign: "center"
  };
  var LABEL_PLATE = {
    backgroundColor: "rgba(16, 16, 16, 0.8)",
    borderRadius: 6,
    paddingHorizontal: 10
  };
  var HIDDEN_RAIL = {
    "create-playlist-grid-option": true,
    "add-more-to-playlist-grid-option": true
  };
  var HIDDEN_TABS = {
    "tab-bar-my-collection": true,
    "tab-bar-media-my-collection": true
  };
  var TAB_FALLBACK = {
    mycollection: "installed",
    mycollection_media: "installed_media"
  };
  var BLANK_LABEL = "msgid_sf_installed";
  var PLAY_LABELS = {"Play Game": true, Play: true, Start: true};
  var PLAY_KEYS = {msgid_play_game: true, msgid_play_game_cta: true};
  var TAB_LIST_NAME = "hubSDKtabList";
  var FOLDER_ROW = "NEXF";
  var VIEW_LIFE = 1000;
  var SEARCH_POLL = 500;
  var SEARCH_WAIT = 180000;
  var RENAME_REFRESH = 200;
  var WATCH_REPORT = 5000;

  function log(text) {
    if (NX)
      NX.log("folders library", text);
  }

  if (!NX)
    return;

  var trace = NX.tracer("folders library");
  var access = NX.access();

  if (!access.kind) {
    log("no module access, skipped");
    return;
  }

  var active = null;
  var accessorPatched = false;
  var conceptPatched = false;
  var providerPatched = false;
  var labelsPatched = false;
  var instance = g.__nexhenInstance || 0;
  var version = g.__nexhenFoldersVersion || 0;
  var listeners = [];
  var space = "game";
  var selectedTitleId = "";
  var optionsOpenFor = "";
  var optionsClosedAt = 0;
  var nativeApp = null;
  var searching = false;
  var typedSearch = "";
  var searchPoll = null;
  var searchTagged = null;
  var folders = readFolders(g.__nexhenFolders);
  var view = null;
  var userSort = typeof g.__nexhenFolderSort === "string" ? g.__nexhenFolderSort : "";
  var sortApplied = "";
  var listFields = null;
  var guessed = null;
  var refreshTimer = null;
  var reported = {};
  var textsSeen = 0;
  var tilesSeen = 0;
  var TEXT_LIMIT = 150;
  var TILE_LIMIT = 4;

  log("starting on " + access.kind + ", instance " + instance + ", version " +
      version + ", sort " + (userSort || "<none>") + ", running " +
      (g.__nexhenRunningTitle || "<none>") + ", title IDs " +
      (g.__nexhenTitleIds ? "on" : "off"));
  trace("folders", NX.summary(folders));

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

  function once(what, text) {
    if (reported[what])
      return;

    reported[what] = true;
    log(text || what);
  }

  function describeRow(row) {
    var keys = [];

    if (!row || typeof row !== "object")
      return NX.show(row, 80);

    for (var key in row)
      if (keys.length < 16)
        keys.push(key);

    return "titleId " + row.titleId + ", keys " + keys.join(",");
  }

  function describeItems(res) {
    var items = res && res.items;

    if (!items || typeof items.length !== "number")
      return "no items list, result " + NX.show(res);

    return items.length + " item(s)" +
           (items.length ? ", first " + describeRow(items[0]) : "") +
           ", result keys " + NX.names(res).join(",");
  }

  function report(key, what, result, describe) {
    if (!result || typeof result.then !== "function") {
      trace(key, what + " returned " + NX.show(result) + ", not a promise");
      return;
    }

    result.then(function (value) {
      trace(key, what + " -> " + describe(value));
    }, function (e) {
      trace(key, what + " rejected: " + e);
    });
  }

  function selectionIsRunning(runningTitle) {
    if (!runningTitle)
      return false;

    if (selectedTitleId === runningTitle)
      return true;

    if (!/^NEXF[0-9]{5}$/.test(selectedTitleId))
      return false;

    var index = parseInt(selectedTitleId.substring(FOLDER_ROW.length), 10) - 1;
    var folder = folders[index];

    return !!folder && folder.titles.indexOf(runningTitle) !== -1;
  }

  function folderLink(titleId) {
    var match = FOLDER_ID.exec(titleId);
    var folder = match && folders[parseInt(match[1], 10) - 1];

    if (!folder)
      return "";

    return HUB_BASE + space + "&nexhenFolder=" +
           encodeURIComponent(folder.name) + "&nexhenTitles=" +
           folder.titles.join(",");
  }

  function relabeled(props, label) {
    var out = NX.copy(props);

    out.label = label;

    if (NX.has(props, "title"))
      out.title = label;

    if (NX.has(props, "titleForMenu"))
      out.titleForMenu = label;

    return out;
  }

  function folderButton(props) {
    if (!props || (props.testID !== "play-play-button" &&
                   props.id !== "play-play-button") ||
        !props.actionData || !props.actionData.params ||
        typeof props.actionData.params.url !== "string")
      return null;

    var titleId = props.actionData.params.url.replace(/^.*[?&]id=/, "")
                      .replace(/&.*$/, "");
    var link = folderLink(titleId);

    if (!link)
      return null;

    var out = relabeled(props, "Open");

    out.actionData = NX.copy(props.actionData);
    out.actionData.params = NX.copy(props.actionData.params);
    out.actionData.params.url = link;
    once("open|" + titleId,
         "play button for folder " + titleId + " now opens " + link);

    return out;
  }

  function decode(text) {
    try {
      return decodeURIComponent(text);
    } catch (e) {
      return text;
    }
  }

  function setActive(params, from) {
    trace("params|" + from, from + " query params " + NX.show(params, 900));

    if (params && typeof params.space === "string" && params.space)
      space = params.space;

    var titles = params && typeof params.nexhenTitles === "string"
                     ? params.nexhenTitles
                     : "";

    if (!titles) {
      if (active)
        log("folder cleared");

      active = null;
      return;
    }

    var name = typeof params.nexhenFolder === "string"
                   ? decode(params.nexhenFolder)
                   : "Folder";
    var key = name + "|" + titles;

    if (active && active.key === key)
      return;

    var wanted = {};
    var list = decode(titles).split(",");
    var count = 0;

    for (var i = 0; i < list.length; i++)
      if (/^[A-Z0-9]{9}$/.test(list[i]) && !wanted[list[i]]) {
        count++;
        wanted[list[i]] = count;
      }

    if (count !== list.length)
      log("ignored " + (list.length - count) + " of " + list.length +
          " id(s) in " + NX.show(titles, 300));

    active = {key: key, name: name, wanted: wanted};
    sortApplied = "";
    log("showing " + name + " (" + count + " title(s)) in " + space +
        ", from " + from);
    trace("wanted", name + " wants " + Object.keys(wanted).join(","));
  }

  function describeAccessor(A) {
    if (!A || (typeof A !== "object" && typeof A !== "function"))
      return NX.show(A, 80);

    return "getItems " + typeof A.getItems + "/" +
           (typeof A.getItems === "function" ? A.getItems.length : "-") +
           ", getTotalCount " + typeof A.getTotalCount + "/" +
           (typeof A.getTotalCount === "function" ? A.getTotalCount.length
                                                  : "-") +
           ", createAdapter " + typeof A.createAdapter +
           ", setEventListener " + typeof A.setEventListener + ", names " +
           NX.names(A).slice(0, 20).join(",");
  }

  function isAccessor(A, name, trusted) {
    if (!A || typeof A.getItems !== "function" ||
        typeof A.getTotalCount !== "function")
      return false;

    return trusted || (typeof A.createAdapter === "function" &&
                       String(A.createAdapter).indexOf(name) !== -1);
  }

  function trackListeners(A, table) {
    var setEventListener = A.setEventListener;

    if (typeof setEventListener !== "function")
      return false;

    A.setEventListener = function (ctx, listener) {
      for (var i = listeners.length - 1; i >= 0; i--)
        if (listeners[i].table === table && listeners[i].ctx === ctx)
          listeners.splice(i, 1);

      if (listener && typeof listener.handler === "function")
        listeners.push({ctx: ctx, listener: listener, table: table});

      trace("listener|" + table,
            "listener for " + table + " " +
                (listener && typeof listener.handler === "function"
                     ? "set"
                     : "cleared (" + NX.show(listener, 80) + ")") +
                ", context " + NX.show(ctx, 120) + ", " + listeners.length +
                " tracked");

      return setEventListener.apply(A, arguments);
    };

    return true;
  }

  function patchConcept(A, trusted) {
    if (A && A.nexhen)
      return true;

    if (!isAccessor(A, "ConceptBrowseItemAccessor", trusted)) {
      log("not the concept list: " + describeAccessor(A));
      return false;
    }

    var getItems = A.getItems;
    var getTotalCount = A.getTotalCount;

    log("concept list is " + describeAccessor(A));

    A.getTotalCount = function () {
      var raw = getTotalCount.apply(A, arguments);

      report("concept|count",
             "concept getTotalCount(" + NX.args(arguments) + ")", raw, NX.show);

      return raw;
    };

    A.getItems = function () {
      var raw = getItems.apply(A, arguments);

      report("concept|items", "concept getItems(" + NX.args(arguments) + ")",
             raw, describeItems);

      return raw;
    };

    A.nexhen = trackListeners(A, CONCEPT_TABLE);
    conceptPatched = conceptPatched || A.nexhen;

    return A.nexhen;
  }

  function patchAccessor(A, trusted) {
    if (A && A.nexhen)
      return true;

    if (!isAccessor(A, "AppBrowseItemAccessor", trusted)) {
      log("not the app list: " + describeAccessor(A));
      return false;
    }

    var getItems = A.getItems;
    var getTotalCount = A.getTotalCount;
    var setSearchCondition = A.setSearchCondition;

    log("app list is " + describeAccessor(A));

    if (!trackListeners(A, ICON_TABLE))
      log("app list has no setEventListener, refreshes will not reach it");

    function scan(ctx, fields, keep, stats) {
      var props = fields;

      if (props && typeof props.indexOf === "function" &&
          props.indexOf("titleId") === -1)
        props = props.concat(["titleId"]);

      var shape = String(props);
      var out = [];
      var total = 0;

      function page(offset, reading) {
        return reading.then(function (res) {
          var items = (res && res.items) || [];

          for (var i = 0; i < items.length; i++)
            if (items[i] && keep(items[i]))
              out.push(items[i]);

          trace("scan|page|" + shape,
                "scan page at " + offset + " of " + total + ", asked " +
                    PAGE + " -> " + describeItems(res) + ", " + out.length +
                    " kept so far");

          var next = offset + items.length;

          return items.length && next < total
                     ? page(next, getItems.call(A, ctx, props, next, PAGE))
                     : out;
        }, function (e) {
          trace("scan|page|" + shape,
                "scan page at " + offset + " of " + total + " rejected: " + e);

          throw e;
        });
      }

      var counting = getTotalCount.call(A, ctx);
      var first;

      try {
        first = getItems.call(A, ctx, props, 0, PAGE);
      } catch (e) {
        first = Promise.reject(e);
      }

      first.then(null, function () {});

      return counting.then(function (count) {
        total = (count && count.totalCount) || 0;

        if (stats)
          stats.total = total;

        trace("scan|count|" + shape,
              "scan of context " + NX.show(ctx, 120) + ": count result " +
                  NX.show(count) + ", reading " + total +
                  " row(s) with fields " + NX.show(props, 200));

        return total ? page(0, first) : out;
      }, function (e) {
        trace("scan|count|" + shape, "scan of context " + NX.show(ctx, 120) +
                                         ": count rejected: " + e);

        throw e;
      });
    }

    function folderRows(ctx, fields) {
      var wanted = active.wanted;
      var name = active.name;
      var stats = {total: 0, seen: 0, first: ""};

      return scan(ctx, fields, function (row) {
        stats.seen++;

        if (!stats.first)
          stats.first = describeRow(row);

        return wanted[row.titleId];
      }, stats).then(function (out) {
        trace("rows|" + name + "|" + String(fields),
              name + ": " + out.length + " of " + stats.seen +
                  " row(s) matched, list reports " + stats.total + ", wanted " +
                  Object.keys(wanted).join(",") + ", fields " +
                  NX.show(fields, 200) + ", first row " +
                  (stats.first || "none"));

        if (!userSort)
          out.sort(function (a, b) {
            return wanted[a.titleId] - wanted[b.titleId];
          });

        if (out.length) {
          var uris = [];

          for (var key in out[0])
            if (typeof out[0][key] === "string" &&
                out[0][key].indexOf(":") > 0 && out[0][key].length < 200)
              uris.push(key + "=" + out[0][key]);

          once("launch", "folder tiles open games directly; first row " +
                             uris.join(" | "));
        }

        for (var i = 0; i < out.length; i++)
          if (typeof out[i].titleId === "string" &&
              TITLE_ID.test(out[i].titleId) &&
              !FOLDER_ID.test(out[i].titleId) &&
              typeof out[i].deeplinkUri === "string" &&
              out[i].deeplinkUri.indexOf(STORE_HUB) === 0) {
            out[i] = NX.copy(out[i]);
            out[i].deeplinkUri = LAUNCH_URI + out[i].titleId;

            if (typeof out[i].hubAppUri === "string")
              out[i].hubAppUri = LAUNCH_URI + out[i].titleId;
          }

        return out;
      }, function (e) {
        trace("rows|" + name, name + ": reading the list failed: " + e);

        throw e;
      });
    }

    function folderRow(index, template) {
      var hub = HUB_BASE + space + "&nexhenFolder=" +
                encodeURIComponent(folders[index].name) + "&nexhenTitles=" +
                folders[index].titles.join(",");
      var row = NX.copy(template);
      var number = String(index + 1);

      while (number.length < 5)
        number = "0" + number;

      row.titleId = FOLDER_ROW + number;
      row.titleName = folders[index].name;
      row.deeplinkUri = hub;
      row.hubAppUri = hub;
      row.icon0PathWithTs = folders[index].icon;
      row.gameListInfo = null;
      row.entitlementInfo = null;

      return row;
    }

    function arrange(rows) {
      var owner = {};
      var members = [];
      var kept = [];
      var front = [];
      var i;

      for (i = 0; i < folders.length; i++) {
        members.push([]);

        for (var t = 0; t < folders[i].titles.length; t++)
          if (!NX.has(owner, folders[i].titles[t]))
            owner[folders[i].titles[t]] = i;
      }

      for (i = 0; i < rows.length; i++)
        if (NX.has(owner, rows[i].titleId))
          members[owner[rows[i].titleId]].push(rows[i]);
        else
          kept.push(rows[i]);

      var sizes = [];

      for (i = 0; i < folders.length; i++) {
        var count = members[i].length;
        var empty = !folders[i].titles.length && space === "game";
        var template = count ? members[i][0] : kept[0];

        sizes.push(folders[i].name + ":" + count);

        if ((count || empty) && template)
          front.push(folderRow(i, template));
      }

      trace("arrange|" + space,
            "main list in " + space + ": " + rows.length + " row(s) in, " +
                kept.length + " outside folders, " + front.length +
                " folder row(s) [" + sizes.join(", ") + "], first row " +
                (rows.length ? describeRow(rows[0]) : "none"));

      return front.concat(kept);
    }

    function arranging() {
      return !active && !searching && folders.length > 0;
    }

    function current(ctx, fields) {
      var mode = active ? "folder|" + active.key
                 : arranging() ? "main|" + version + "|" + space
                 : typedSearch ? "search|" + space : null;

      if (!mode) {
        trace("mode", "list left alone: no folder open, searching " +
                          searching + ", " + folders.length + " folder(s)");
        return null;
      }

      trace("mode", "list mode " + mode + ", sort " + (userSort || "<none>"));

      var key = mode + "|" + userSort + "|" + typedSearch + "|" + String(fields);

      if (view && view.ctx === ctx && view.key === key &&
          Date.now() - view.at < VIEW_LIFE)
        return view.rows;

      var all = scan(ctx, fields, function () {
        return true;
      });
      var rows = active ? folderRows(ctx, fields)
                 : arranging() ? all.then(arrange) : all;

      if (typedSearch)
        rows = rows.then(searchRows);

      view = {ctx: ctx, key: key, at: Date.now(), rows: rows};

      return rows;
    }

    A.getTotalCount = function (ctx) {
      var known = !!listFields;
      var rows = current(ctx, listFields || ["titleId"]);
      var what = "getTotalCount(" + NX.args(arguments) + ")" +
                 (known ? "" : " before the list's fields are known");

      if (!rows) {
        var raw = getTotalCount.apply(A, arguments);

        report("count|raw", what + " passed through", raw, NX.show);

        return raw;
      }

      var counted = Promise.all([getTotalCount.call(A, ctx), rows])
          .then(function (results) {
            var count = NX.copy(results[0] || {});

            count.totalCount = results[1].length + (active && active.bump || 0);

            if (!known)
              guessed = {ctx: ctx, rows: results[1].length};

            return count;
          });

      report("count|" + (active ? "folder" : "main"),
             what + (active ? " for the folder" : " for the main list"),
             counted, NX.show);

      return counted;
    };

    A.getItems = function (ctx, fields, offset, limit) {
      if (fields && typeof fields.length === "number")
        listFields = fields;

      var rows = current(ctx, fields);
      var what = "getItems(" + NX.args(arguments) + ")";

      if (!rows) {
        var raw = getItems.apply(A, arguments);

        report("items|raw", what + " passed through", raw, describeItems);

        return raw;
      }

      var start = offset || 0;
      var size = limit == null ? PAGE : limit;
      var sliced = rows.then(function (list) {
        if (guessed && guessed.ctx === ctx) {
          var counted = guessed.rows;

          guessed = null;

          if (counted !== list.length) {
            log("the count of " + counted +
                " was read before the list's fields were known, the list has " +
                list.length + " row(s), refreshing");
            schedule();
          }
        }

        return {ctxId: ctx, offset: start, items: list.slice(start, start + size)};
      });

      report("items|" + (active ? "folder" : "main"),
             what + (active ? " for the folder" : " for the main list"), sliced,
             describeItems);

      return sliced;
    };

    if (typeof setSearchCondition === "function")
      A.setSearchCondition = function (ctx) {
        var what = NX.args(arguments);

        if (view && view.ctx === ctx)
          view = null;

        trace("condition|" + what, "setSearchCondition(" + what + ")");

        return setSearchCondition.apply(A, arguments);
      };

    if (A.getItems === getItems || A.getTotalCount === getTotalCount)
      log("app list methods could not be replaced, the list stays stock");

    A.nexhen = true;
    accessorPatched = true;

    return true;
  }

  function sortKey(item) {
    var value = item && item.value;

    return value && typeof value.fieldName === "string"
               ? value.fieldName + "|" + value.direction
               : "";
  }

  function searchRows(rows) {
    var wanted = typedSearch.toLowerCase();
    var out = [];

    for (var i = 0; i < rows.length; i++)
      if (typeof rows[i].titleName === "string" &&
          rows[i].titleName.toLowerCase().indexOf(wanted) !== -1)
        out.push(rows[i]);

    trace("search|" + typedSearch + "|" + rows.length,
          "search \"" + typedSearch + "\": " + out.length + " of " +
              rows.length + " row(s)");

    return out;
  }

  function stopSearchPoll() {
    if (searchPoll && typeof g.clearInterval === "function")
      g.clearInterval(searchPoll);

    searchPoll = null;
  }

  g.__nexhenSearchDone = function (text, accepted) {
    stopSearchPoll();

    if (!accepted || typeof text !== "string")
      return;

    var next = text.replace(/^\s+|\s+$/g, "");

    if (next === typedSearch)
      return;

    typedSearch = next;
    log(typedSearch ? "searching for \"" + typedSearch + "\"" : "search cleared");
    view = null;
    schedule();
  };

  function openSearch() {
    if (!g.console || !g.console.log || typeof g.setInterval !== "function")
      return;

    var instance = g.__nexhenInstance || 0;
    var started = Date.now();

    stopSearchPoll();
    g.console.log("[nexHEN] folders search " + instance + " " + typedSearch);
    searchPoll = g.setInterval(function () {
      if (Date.now() - started > SEARCH_WAIT) {
        stopSearchPoll();
        return;
      }

      g.console.log("[nexHEN] folders search poll " + instance);
    }, SEARCH_POLL);
  }

  var searchParts = null;

  function searchButton(create) {
    if (!searchParts) {
      var buttons = NX.modules(function (ex) {
        return typeof ex.IconButton === "function";
      });
      var natives = NX.modules(isNative);

      if (!buttons.length || !natives.length)
        return null;

      searchParts = {Button: buttons[0].exports.IconButton,
                     View: natives[0].exports.View};
      log("search button built from modules " + buttons[0].id + " and " +
          natives[0].id);
    }

    return create(searchParts.View,
                  {key: "nexhen-search", style: {height: 72, width: 72}},
                  create(searchParts.Button, {
                    onPress: openSearch,
                    style: {height: "100%", width: "100%"},
                    iconId: "search",
                    testID: "nexhen-search-icon",
                    name: "nexhenSearchIcon",
                    accessibilitySpeakable: true,
                    accessibilityLabel: "Search",
                    legacy: false
                  }));
  }

  function withSearch(props, create) {
    if (access.kind !== "haul" || !NX.has(props, "sortFilter") ||
        typeof props.renderContentComponent !== "function")
      return null;

    var button = searchButton(create);

    if (!button)
      return null;

    var next = NX.copy(props);

    next.additionalOptions =
        Array.prototype.slice.call(props.additionalOptions || []).concat([button]);

    if (props.sortFilter && typeof props.sortFilter === "object") {
      var sort = props.sortFilter.selectedSort;

      if (!searchTagged || searchTagged.sort !== sort ||
          searchTagged.text !== typedSearch)
        searchTagged = {sort: sort, text: typedSearch,
                        copy: sort && typeof sort === "object" ? NX.copy(sort)
                                                               : sort};

      next.sortFilter = NX.copy(props.sortFilter);
      next.sortFilter.selectedSort = searchTagged.copy;
    }

    once("search", "search button added to the library");

    return next;
  }

  var HIDDEN_MENU = {MENU_ID_ADD_TO_PLAYLIST_MENU: true};

  function withoutGameLists(props) {
    var next = NX.withoutMenuItems(props, HIDDEN_MENU);

    if (next)
      once("gamelist", "removed Add to Game List from an options menu");

    return next;
  }

  function searchFirst(React, props, children) {
    if (access.kind !== "haul" || props.name !== "option-container" ||
        !React || typeof React.cloneElement !== "function")
      return null;

    var list = children.length === 1 && Array.isArray(children[0])
                   ? children[0]
                   : children;
    var at = -1;

    for (var i = 0; i < list.length; i++) {
      var inner = list[i] && list[i].props && list[i].props.children;

      if (inner && inner.key === "nexhen-search")
        at = i;
    }

    if (at <= 0)
      return null;

    var out = [React.cloneElement(list[at], {name: "first-option"})];

    for (var j = 0; j < list.length; j++)
      if (j !== at)
        out.push(j === 0 ? React.cloneElement(list[j], {name: ""}) : list[j]);

    once("search-first", "search button moved above sort");

    return out;
  }

  function untaggedHeader(props) {
    if (!active || !props.metadata || typeof props.title !== "string" ||
        !NX.has(props, "imageSrc"))
      return null;

    var next = NX.copy(props);

    next.metadata = null;
    once("header", "folder header drawn without a platform tag");

    return next;
  }

  var FOLDER_SORT = {
    label: "Folder Default",
    accessibilityLabel: "Folder Default",
    enabled: true,
    value: {fieldName: "nexhenFolder", direction: "folder"}
  };

  function isFolderSort(item) {
    return sortKey(item) === sortKey(FOLDER_SORT);
  }

  function withFolderSort(props, next) {
    if (!active)
      return next;

    var options = props.sortOptions;
    var listed = false;

    for (var i = 0; i < options.length; i++)
      if (isFolderSort(options[i]))
        listed = true;

    if (!listed) {
      next = next || NX.copy(props);
      next.sortOptions = [FOLDER_SORT].concat(Array.prototype.slice.call(options));
    }

    if (!userSort && !isFolderSort(props.selectedSort)) {
      next = next || NX.copy(props);
      next.selectedSort = FOLDER_SORT;
    }

    return next;
  }

  function sortMenu(props) {
    var change = props.onSortChange;

    if (change.nexhen) {
      applySort(props, change.original);

      return withFolderSort(props, null);
    }

    var next = NX.copy(props);

    next.onSortChange = function (item) {
      if (isFolderSort(item)) {
        userSort = "";
        sortApplied = "";
        view = null;

        if (g.console && g.console.log)
          g.console.log("[nexHEN] folders sort ");

        schedule();

        return undefined;
      }

      var key = sortKey(item);

      if (key) {
        userSort = key;
        sortApplied = key;
        view = null;

        if (g.console && g.console.log)
          g.console.log("[nexHEN] folders sort " + key);

        schedule();
      }

      return change.apply(this, arguments);
    };
    next.onSortChange.nexhen = true;
    next.onSortChange.original = change;

    applySort(props, change);

    return withFolderSort(props, next);
  }

  function applySort(props, change) {
    if (!active || !userSort || sortApplied === userSort ||
        typeof g.setTimeout !== "function")
      return;

    var options = props.sortOptions;
    var shown = sortKey(props.selectedSort);

    sortApplied = userSort;

    if (shown === userSort)
      return;

    for (var i = 0; i < options.length; i++)
      if (sortKey(options[i]) === userSort) {
        var option = options[i];

        g.setTimeout(function () {
          try {
            change(option);
          } catch (e) {
            log("restoring the sort failed: " + e);
          }
        }, 0);

        return;
      }
  }

  var textType = null;
  var textSearched = false;

  function isNative(exported) {
    return NX.has(exported, "Text") && NX.has(exported, "View") &&
           NX.has(exported, "StyleSheet");
  }

  function noteText(type) {
    if (!textType && type && type.displayName === "Text") {
      textType = type;
      log("title ID text taken from a text element");
    }
  }

  function nativeText() {
    if (textType || textSearched)
      return textType;

    textSearched = true;

    var found = NX.modules(isNative).concat(NX.modules(isNative, true));

    for (var i = 0; i < found.length && !textType; i++)
      if (found[i].exports.Text) {
        textType = found[i].exports.Text;
        log("title ID text taken from module " + found[i].id);
      }

    if (!textType)
      log("no text component among " + found.length +
          " module(s), waiting for a text element");

    return textType;
  }

  var rowTables = [];

  function spaceRows() {
    var room = g.__nexhenTitleIds ? LABEL_ROOM : 0;

    for (var i = 0; i < rowTables.length; i++) {
      var kept = rowTables[i];

      for (var columns in kept.stock)
        if (NX.has(kept.stock, columns))
          kept.table[columns].paddingVertical = kept.stock[columns] + room;
    }

    if (rowTables.length)
      once("rows|" + room, "grid rows spaced by " + room + " extra in " +
                               rowTables.length + " table(s)");
  }

  function watchRows(exports) {
    var table = exports.GridPadding;

    if (!table || typeof table !== "object")
      return false;

    for (var i = 0; i < rowTables.length; i++)
      if (rowTables[i].table === table)
        return true;

    var stock = {};

    for (var columns in table)
      if (NX.has(table, columns) && table[columns] &&
          typeof table[columns].paddingVertical === "number")
        stock[columns] = table[columns].paddingVertical;

    rowTables.push({table: table, stock: stock});
    spaceRows();

    return true;
  }

  var focusedTile = null;
  var focusWatchers = [];
  var focusHandlers = {};
  var focusLabel = null;

  function tileFocus(tile) {
    if (focusedTile === tile)
      return;

    focusedTile = tile;

    var watchers = focusWatchers.slice();

    for (var i = 0; i < watchers.length; i++)
      watchers[i]();
  }

  function focusHandler(tile, which, original) {
    var key = tile + "|" + which;
    var kept = focusHandlers[key];

    if (kept && kept.original === original)
      return kept.wrapped;

    var wrapped = function () {
      if (which === "onFocus")
        tileFocus(tile);
      else if (focusedTile === tile)
        tileFocus(null);

      return original.apply(this, arguments);
    };

    focusHandlers[key] = {original: original, wrapped: wrapped};

    return wrapped;
  }

  function watchedTile(React, tile, child) {
    if (!child || !child.props || typeof child.props.onFocus !== "function" ||
        typeof child.props.onBlur !== "function" ||
        typeof React.cloneElement !== "function")
      return null;

    return React.cloneElement(child, {
      onFocus: focusHandler(tile, "onFocus", child.props.onFocus),
      onBlur: focusHandler(tile, "onBlur", child.props.onBlur)
    });
  }

  function watchedTiles(React, tile, children) {
    var out = [];
    var watched = false;

    for (var i = 0; i < children.length; i++) {
      var next = watchedTile(React, tile, children[i]);

      watched = watched || !!next;
      out.push(next || children[i]);
    }

    if (!watched)
      once("no focus", "tile " + tile + " has no focus handlers, no title ID");

    return watched ? out : null;
  }

  function labelText(id) {
    var versions = g.__nexhenVersions;

    return versions && typeof versions[id] === "string"
               ? id + "  v" + versions[id] : id;
  }

  function focusLabelFor(React, make) {
    if (focusLabel)
      return focusLabel;

    focusLabel = function (props) {
      var state = React.useState(focusedTile === props.tile);
      var shown = state[0];
      var show = state[1];

      React.useEffect(function () {
        var watcher = function () {
          show(focusedTile === props.tile);
        };

        focusWatchers.push(watcher);
        watcher();

        return function () {
          var at = focusWatchers.indexOf(watcher);

          if (at !== -1)
            focusWatchers.splice(at, 1);
        };
      }, [props.tile]);

      if (!shown)
        return null;

      once("title ids", "title ID drawn under the focused tile, first " +
                            props.id);

      return make(props.View, {pointerEvents: "none", style: LABEL_BOX},
                  make(props.View, {style: LABEL_PLATE},
                       make(props.Text, {numberOfLines: 1, style: LABEL_TEXT},
                            labelText(props.id))));
    };

    return focusLabel;
  }

  function tileLabel(View, testID, React, make, children) {
    if (!g.__nexhenTitleIds || typeof make !== "function" || !React ||
        typeof React.useState !== "function")
      return null;

    var match = TILE_ID.exec(testID);

    if (!match)
      return null;

    var tiles = watchedTiles(React, match[2], children);
    var Text = tiles && match[1] && nativeText();

    if (!Text)
      return tiles;

    var id = match[1];
    var folder = FOLDER_ID.exec(id);

    if (folder) {
      id = String(parseInt(folder[1], 10));

      while (id.length < LABEL_DIGITS)
        id = "0" + id;
    }

    tiles.push(make(focusLabelFor(React, make),
                    {key: "nexhen-title-id", tile: match[2], id: id,
                     View: View, Text: Text}));

    return tiles;
  }

  var tabBarSeen = false;
  var tabBarOpacity = null;
  function tabListProp(props) {
    var keys = NX.names(props);

    for (var i = 0; i < keys.length; i++) {
      var value = props[keys[i]];

      if (typeof value !== "string")
        continue;

      if (value === TAB_LIST_NAME)
        return keys[i];

      if (value.toLowerCase().indexOf("tablist") !== -1)
        once("tab-list-seen|" + keys[i] + "=" + value,
             "tab list element " + keys[i] + "=" + value + ", props " +
                 keys.join(","));
    }

    return "";
  }

  function hiddenTabBar(props) {
    var next = NX.copy(props);
    var shown = props.tabListOpacity;

    next.tabListStyle = NX.copy(props.tabListStyle || {});
    next.tabListStyle.opacity = 0;
    next.tabListStyle.width = 0;
    next.tabListStyle.height = 0;
    next.tabListStyle.display = "none";

    if (shown && typeof shown === "object" &&
        typeof shown.setValue === "function" &&
        typeof shown.constructor === "function") {
      if (!tabBarOpacity)
        tabBarOpacity = new shown.constructor(0);

      next.tabListOpacity = tabBarOpacity;
    }

    if (!tabBarSeen) {
      tabBarSeen = true;
      log("tab bar element hidden, opacity value " +
          (tabBarOpacity ? "replaced" : NX.show(shown, 60)));
    }

    return next;
  }

  function hideTabs(React) {
    var create = React && React.createElement;

    if (typeof create !== "function" || create.nexhen)
      return;

    var wrapped = function (type, props) {
      noteText(type);

      if (props && props.testID === "tile-options-menu" &&
          typeof props.titleId === "string") {
        var menuTitle = props.titleId.replace(/_[0-9]+$/, "");

        if (TITLE_ID.test(menuTitle)) {
          selectedTitleId = menuTitle;
          once("menu|" + menuTitle, "options menu element for " + menuTitle);

          if (props.open) {
            optionsOpenFor = menuTitle;
            optionsClosedAt = 0;
          } else if (optionsOpenFor === menuTitle && !optionsClosedAt) {
            optionsClosedAt = Date.now();
          }

          if (props.open && typeof props.onClose === "function" &&
              !props.onClose.nexhen) {
            var onClose = props.onClose;
            var tracked = NX.copy(props);
            var menuCloseArgs = Array.prototype.slice.call(arguments);

            if (!onClose.nexhenClose) {
              onClose.nexhenClose = function () {
                if (optionsOpenFor && !optionsClosedAt)
                  optionsClosedAt = Date.now();

                return onClose.apply(this, arguments);
              };
              onClose.nexhenClose.nexhen = true;
            }

            tracked.onClose = onClose.nexhenClose;
            menuCloseArgs[1] = tracked;

            return create.apply(this, menuCloseArgs);
          }
        }
      }

      if (props && (props.testID === "play-play-button" ||
                    props.id === "play-play-button") &&
          props.actionData && props.actionData.params &&
          typeof props.actionData.params.url === "string") {
        var playTitle = props.actionData.params.url.replace(/^.*[?&]id=/, "")
                            .replace(/&.*$/, "");

        var opener = folderButton(props);

        if (opener) {
          var openArgs = Array.prototype.slice.call(arguments);

          openArgs[1] = opener;

          return create.apply(this, openArgs);
        }

        if (TITLE_ID.test(playTitle)) {
          selectedTitleId = playTitle;
          once("play|" + playTitle, "play button for " + playTitle);

          if (playTitle === g.__nexhenRunningTitle) {
            var label = g.__nexhenRunningMedia ? "Close Media" : "Close Game";
            var relabeledArgs = Array.prototype.slice.call(arguments);

            relabeledArgs[1] = relabeled(props, label);
            once("relabel|" + playTitle, "play button for " + playTitle +
                                             " now reads " + label);

            return create.apply(this, relabeledArgs);
          }
        }
      }

      if (props && typeof props.onSortChange === "function" &&
          props.sortOptions && typeof props.sortOptions.length === "number") {
        var menu = sortMenu(props);

        if (menu) {
          var menuArgs = Array.prototype.slice.call(arguments);

          menuArgs[1] = menu;

          return create.apply(this, menuArgs);
        }
      }

      if (props && typeof props.testID === "string" &&
          props.testID.indexOf("library-tile-") === 0) {
        var tileArgs = Array.prototype.slice.call(arguments);
        var labelled = tileLabel(type, props.testID, React, create,
                                 tileArgs.slice(2));

        if (labelled)
          return create.apply(this, tileArgs.slice(0, 2).concat(labelled));
      }

      if (props && access.kind === "haul" &&
          typeof props.onIconPress === "function" &&
          NX.has(props, "showTooltip") && props.showTooltip !== false) {
        var quietArgs = Array.prototype.slice.call(arguments);

        quietArgs[1] = NX.copy(props);
        quietArgs[1].showTooltip = false;

        return create.apply(this, quietArgs);
      }

      var reordered = props && searchFirst(
          React, props, Array.prototype.slice.call(arguments, 2));

      if (reordered)
        return create.apply(this, [type, props].concat(reordered));

      var searchable = props && withSearch(props, create);

      if (searchable) {
        var searchArgs = Array.prototype.slice.call(arguments);

        searchArgs[1] = searchable;

        return create.apply(this, searchArgs);
      }

      var header = props && untaggedHeader(props);

      if (header) {
        var headerArgs = Array.prototype.slice.call(arguments);

        headerArgs[1] = header;

        return create.apply(this, headerArgs);
      }

      if (props && props.testID === "hubsdk-TabViewPS") {
        var args = Array.prototype.slice.call(arguments);
        args[1] = hiddenTabBar(props);

        return create.apply(this, args);
      }

      return create.apply(this, arguments);
    };

    wrapped.nexhen = true;

    try {
      React.createElement = wrapped;

      if (React.default && React.default.createElement === create)
        React.default.createElement = wrapped;

      log("tab bar hidden: " + (React.createElement === wrapped));
    } catch (e) {
      log("hiding the tab bar failed: " + e);
    }
  }

  function patchProvider(Context) {
    var React = NX.react([HAUL_REACT]);

    if (Context && Context.nexhen)
      return true;

    if (!Context || !React || !Context.Provider) {
      log("hub context not usable: context " + typeof Context + ", React " +
          typeof React + ", Provider " + typeof (Context && Context.Provider));
      return false;
    }

    var Real = Context.Provider;

    Context.Provider = function (props) {
      try {
        setActive(props && props.value && props.value.queryParams, "provider");
      } catch (e) {
        log("reading hub params failed: " + e);
      }

      return React.createElement(Real, props);
    };

    if (Context.Provider === Real)
      log("hub context Provider could not be replaced");

    Context.nexhen = true;
    providerPatched = true;
    hideTabs(React);

    return true;
  }

  function patchLabels(I18n) {
    if (I18n && I18n.t && I18n.t.nexhen)
      return true;

    if (!I18n || typeof I18n.t !== "function") {
      log("labels not usable: I18nPS " + typeof I18n + ", t " +
          typeof (I18n && I18n.t));
      return false;
    }

    var translate = I18n.t;
    var wrapped = function (key, args) {
      if (key === BLANK_LABEL)
        return String.fromCharCode(160);

      var text = translate.apply(this, arguments);

      if (active && textsSeen < TEXT_LIMIT && !reported["text|" + key]) {
        textsSeen++;
        once("text|" + key,
             "text asked in a folder: " + key + " = " + NX.show(text, 60));
      }

      if ((PLAY_LABELS[text] || PLAY_KEYS[key]) &&
          (space === "game" || space === "media")) {
        if (selectionIsRunning(g.__nexhenRunningTitle))
          return g.__nexhenRunningMedia ? "Close Media" : "Close Game";
      }

      if (active && TITLE_LABELS.indexOf(key) !== -1)
        return active.name;

      if (!active || LABELS.indexOf(key) === -1)
        return text;

      return active.name;
    };

    wrapped.nexhen = true;
    I18n.t = wrapped;
    labelsPatched = true;

    if (I18n.t !== wrapped)
      log("labels could not be replaced");

    return true;
  }

  function guarded(what, work) {
    return function (exports, id) {
      try {
        var done = work(exports, id);

        log(what + " " + (done ? "patched" : "not patched") + " in module " + id);
      } catch (e) {
        log("patching " + what + " failed in module " + id + ": " + e);
      }
    };
  }

  function closeRunningPlay(meta) {
    var running = g.__nexhenRunningTitle;

    if (!running || !meta || !meta.buttons || typeof meta.buttons.length !== "number")
      return meta;

    var changed = false;
    var buttons = [];

    for (var i = 0; i < meta.buttons.length; i++) {
      var button = meta.buttons[i];
      var url = button && button.action && button.action.params &&
                        typeof button.action.params.url === "string"
                    ? button.action.params.url
                    : "";

      if (url === "psgm:play?id=" + running) {
        var closing = NX.copy(button);

        closing.action = NX.copy(button.action);
        closing.action.params = NX.copy(button.action.params);
        closing.action.params.url = url + "&nexhenClose=1";
        button = closing;
        changed = true;
      }

      buttons.push(button);
    }

    if (!changed)
      return meta;

    var out = NX.copy(meta);

    out.buttons = buttons;
    once("close|" + running, "play button for " + running + " now closes it");

    return out;
  }

  NX.watch("getPlayMetadata", guarded("play metadata", function (exports) {
    var original = exports.getPlayMetadata;

    if (typeof original !== "function")
      return false;

    if (original.nexhen)
      return true;

    var wrapped = function () {
      var result = original.apply(this, arguments);

      return Promise.resolve(result).then(function (meta) {
        try {
          return closeRunningPlay(meta);
        } catch (e) {
          log("play metadata failed: " + e);

          return meta;
        }
      });
    };

    wrapped.nexhen = true;

    Object.defineProperty(exports, "getPlayMetadata", {
      configurable: true,
      enumerable: true,
      get: function () {
        return wrapped;
      }
    });

    return exports.getPlayMetadata === wrapped;
  }));

  NX.watch("NativeApp", guarded("native app", function (exports) {
    var native = exports.NativeApp;

    if (!native || typeof native.killApp !== "function")
      return false;

    nativeApp = native;

    return true;
  }));

  NX.watch("LinkingPS", guarded("linking", function (exports) {
    var linking = exports.LinkingPS;

    if (!linking || typeof linking.openURL !== "function")
      return false;

    if (linking.openURL.nexhen)
      return true;

    var open = linking.openURL;
    var wrapped = function (url) {
      var closing = typeof url === "string" &&
                    (url.indexOf("nexhenClose=1") !== -1 ||
                     (g.__nexhenRunningTitle &&
                      optionsOpenFor === g.__nexhenRunningTitle &&
                      (!optionsClosedAt || Date.now() - optionsClosedAt < 1500) &&
                      url === LAUNCH_URI + g.__nexhenRunningTitle));

      if (closing) {
        once("closing|" + url, "closing the running game from " + url);

        if (nativeApp && g.__nexhenRunningTitle) {
          try {
            return Promise.resolve(nativeApp.killApp(g.__nexhenRunningTitle));
          } catch (e) {
            log("killApp failed: " + e);
          }
        }

        if (g.console && g.console.log)
          g.console.log("[nexHEN] folders close game");

        return Promise.resolve(true);
      }

      return open.apply(this, arguments);
    };

    wrapped.nexhen = true;
    linking.openURL = wrapped;

    return linking.openURL === wrapped;
  }));

  NX.watch("AppBrowseItemAccessor", guarded("accessor", function (exports) {
    return patchAccessor(exports.AppBrowseItemAccessor, true);
  }));

  NX.watch("ConceptBrowseItemAccessor", guarded("concept list", function (exports) {
    return patchConcept(exports.ConceptBrowseItemAccessor, true);
  }));

  NX.watch("HubAppContext", guarded("hub context", function (exports) {
    return patchProvider(exports.HubAppContext);
  }));

  NX.watch("I18nPS", guarded("labels", function (exports) {
    return patchLabels(exports.I18nPS);
  }));

  NX.watch("GridPadding", guarded("grid rows", watchRows));

  NX.watch("getSortFilterHeader", guarded("sort header", function (exports) {
    var original = exports.getSortFilterHeader;

    if (typeof original !== "function")
      return false;

    if (original.nexhen)
      return true;

    var wrapped = function () {
      var args = Array.prototype.slice.call(arguments);

      if (active && !userSort)
        args[0] = FOLDER_SORT;

      var text = original.apply(this, args);

      if (!typedSearch)
        return text;

      var found = "Search: \"" + typedSearch + "\"";

      return text ? text + " | " + found : found;
    };

    wrapped.nexhen = true;

    Object.defineProperty(exports, "getSortFilterHeader", {
      configurable: true,
      enumerable: true,
      get: function () {
        return wrapped;
      }
    });

    return exports.getSortFilterHeader === wrapped;
  }));

  NX.watch("useTileOptionsMenu", guarded("tile options", function (exports) {
    var original = exports && exports.useTileOptionsMenu;

    if (original && original.nexhen)
      return true;

    if (typeof original !== "function")
      return false;

    var wrapped = function (options) {
      var result = original.apply(this, arguments);

      if (!result || typeof result.onOptionsKeyDown !== "function" ||
          !options || typeof options.titleId !== "string" ||
          (!TITLE_ID.test(options.titleId) &&
           !/^NEXF[0-9]{5}$/.test(options.titleId)))
        return result;

      var out = NX.copy(result);
      var press = result.onOptionsKeyDown;

      out.onOptionsKeyDown = function () {
        selectedTitleId = options.titleId;
        once("options-title|" + selectedTitleId,
             "Options opened for " + selectedTitleId);

        return press.apply(this, arguments);
      };

      return out;
    };

    wrapped.nexhen = true;
    exports.useTileOptionsMenu = wrapped;

    if (exports.useTileOptionsMenu !== wrapped)
      log("tile options export could not be replaced");

    return true;
  }));

  if (access.kind === "haul") {
    var load = access.haul.l;

    var applyHaul = function () {
      var entry = access.cache[ACCESSOR_MODULE];
      var concept = access.cache[CONCEPT_MODULE];

      if (!accessorPatched && entry && entry.l)
        guarded("accessor", function (exports) {
          return patchAccessor(exports, false);
        })(entry.exports, ACCESSOR_MODULE);

      if (!conceptPatched && concept && concept.l)
        guarded("concept list", function (exports) {
          return patchConcept(exports, false);
        })(concept.exports, CONCEPT_MODULE);
    };

    access.haul.l = function (id) {
      var result = load.apply(this, arguments);

      if (id === ACCESSOR_MODULE || id === CONCEPT_MODULE)
        applyHaul();

      return result;
    };

    applyHaul();

    try {
      access.require(HUB_CONTEXT_MODULE);
    } catch (e) {
      log("loading hub context module " + HUB_CONTEXT_MODULE + " failed: " + e);
    }
  }

  if (!labelsPatched)
    try {
      var holder = NX.dllExport("I18nPS");
      var ps = holder ? holder : (typeof g.base_dll === "function"
                                      ? g.base_dll(HAUL_REACT_NATIVE_PS)
                                      : null);

      patchLabels(ps && ps.I18nPS);
    } catch (e) {
      log("patching labels failed: " + e);
    }

  var chain = 0;

  function runningChanged(title) {
    log("running title now " + (title || "<none>") + ", folder " + !!active);

    if (!active || typeof g.setTimeout !== "function") {
      refresh();

      return;
    }

    var shown = active;

    shown.bump = 1;
    refresh();

    g.setTimeout(function () {
      shown.bump = 0;
      refresh();
    }, RENAME_REFRESH);
  }

  (function () {
    var current = g.__nexhenRunningTitle;

    try {
      Object.defineProperty(g, "__nexhenRunningTitle", {
        configurable: true,
        get: function () {
          return current;
        },
        set: function (value) {
          var changed = value !== current;

          current = value;

          if (changed)
            runningChanged(value);
        }
      });
    } catch (e) {
      log("running watch failed: " + e);
    }
  })();

  (function () {
    var shown = !!g.__nexhenTitleIds;

    try {
      Object.defineProperty(g, "__nexhenTitleIds", {
        configurable: true,
        get: function () {
          return shown;
        },
        set: function (value) {
          var changed = !!value !== shown;

          shown = !!value;

          if (changed) {
            log("title IDs on tiles " + (shown ? "on" : "off"));
            spaceRows();
            schedule();
          }
        }
      });
    } catch (e) {
      log("title ID watch failed: " + e);
    }
  })();

  function refresh() {
    view = null;
    trace("refresh", "refreshing " + listeners.length + " list(s), folder " +
                         (active ? active.name : "<none>"));

    for (var j = 0; j < listeners.length; j++) {
      try {
        listeners[j].listener.handler({TableName: listeners[j].table});
      } catch (e) {
        log("list refresh failed: " + e);
      }
    }
  }

  function schedule() {
    if (refreshTimer || typeof g.setTimeout !== "function")
      return;

    refreshTimer = g.setTimeout(function () {
      refreshTimer = null;
      refresh();
    }, 0);
  }

  function noteSearch(text) {
    var now = typeof text === "string" && text.length > 0;

    if (now === searching)
      return;

    searching = now;
    log("search " + (now ? "started" : "ended"));
    schedule();
  }

  function dropped(what, parents) {
    once("drop " + what, "removed " + what);
    chain = parents;

    return NX.DROP;
  }

  function isTab(entry) {
    return !!entry && typeof entry === "object" &&
           typeof entry.testID === "string" &&
           entry.testID.indexOf("tab-bar-") === 0;
  }

  function trimTabs(list) {
    var out = [];

    for (var i = 0; i < list.length; i++)
      if (!(isTab(list[i]) && HIDDEN_TABS[list[i].testID]))
        out.push(list[i]);

    return out;
  }

  function launchable(data) {
    if (!data || typeof data !== "object" ||
        typeof data.tileDeeplinkUri !== "string" ||
        data.tileDeeplinkUri.indexOf(STORE_HUB) !== 0 ||
        typeof data.titleId !== "string" || !TITLE_ID.test(data.titleId) ||
        FOLDER_ID.test(data.titleId) ||
        data.isInMediaSpace || data.isInstalled === false ||
        data.isExtHDDDisconnectedTitle || data.numTitles > 1)
      return data;

    var out = NX.copy(data);

    out.tileDeeplinkUri = LAUNCH_URI + data.titleId;
    once("launch", "tiles open the title directly");

    return out;
  }

  function libraryElement(type, props) {
    noteText(type);

    var value = props.value;

    if (value && typeof value === "object" && value.queryParams &&
        NX.has(value, "isHubFocused"))
      setActive(value.queryParams, "element");

    if (typeof props.iconTestID === "string" && HIDDEN_RAIL[props.iconTestID])
      return dropped(props.iconTestID, 1);

    if (chain > 0 && props.children === null) {
      chain--;

      return NX.DROP;
    }

    chain = 0;

    var next = null;

    if (NX.has(props, "searchText"))
      noteSearch(props.searchText);

    if (typeof props.defaultTab === "string" && TAB_FALLBACK[props.defaultTab]) {
      next = NX.copy(props);
      next.defaultTab = TAB_FALLBACK[props.defaultTab];
    }

    if (props.testID === "hubsdk-TabViewPS")
      next = hiddenTabBar(next || props);

    var tabListKey = props.testID === "hubsdk-TabViewPS" ? "" : tabListProp(props);

    if (tabListKey && props.focusable !== false) {
      next = NX.copy(next || props);
      next.focusable = false;
      once("tab-list-focus|" + tabListKey,
           "tab list made unfocusable through " + tabListKey + ", props " +
               NX.names(props).join(","));
    }

    next = untaggedHeader(next || props) || next;
    next = withoutGameLists(next || props) || next;
    next = folderButton(next || props) || next;

    if (typeof props.onSortChange === "function" && props.sortOptions &&
        typeof props.sortOptions.length === "number") {
      var menu = sortMenu(next || props);

      if (menu)
        next = menu;
    }

    if (typeof props.testID === "string" &&
        props.testID.indexOf("library-tile-") === 0) {
      var React = NX.react([HAUL_REACT]);
      var labelled = tileLabel(
          type, props.testID, React, React && React.createElement,
          [].concat(props.children === undefined ? [] : props.children));

      if (labelled) {
        next = next || NX.copy(props);
        next.children = labelled;
      }
    }

    var appData = props.appBrowseData;
    var conceptData = props.conceptBrowseData;

    if ((appData || conceptData) && tilesSeen < TILE_LIMIT) {
      tilesSeen++;
      log("tile data " + tilesSeen + ": app " + NX.show(appData, 240) +
          ", concept " + NX.show(conceptData, 240));
    }

    var app = launchable(appData);
    var concept = launchable(conceptData);

    if (app !== props.appBrowseData || concept !== props.conceptBrowseData) {
      next = next || NX.copy(props);

      if (app !== props.appBrowseData)
        next.appBrowseData = app;

      if (concept !== props.conceptBrowseData)
        next.conceptBrowseData = concept;
    }

    for (var k in props) {
      var item = props[k];

      if (!item || typeof item !== "object")
        continue;

      var tabs = Array.isArray(item) ? item : item.tabs;

      if (Array.isArray(tabs) && tabs.length && isTab(tabs[0])) {
        var trimmed = trimTabs(tabs);

        if (trimmed.length === tabs.length)
          continue;

        next = next || NX.copy(props);

        if (Array.isArray(item)) {
          next[k] = trimmed;
        } else {
          next[k] = NX.copy(item);
          next[k].tabs = trimmed;
        }

        once("tabs", "removed the Your Collection tab");
      } else if (item.isSearchDisabled === true &&
                 typeof item.openOSKLocationSceneName === "string" &&
                 item.openOSKLocationSceneName.indexOf(":installed") !== -1) {
        item.isSearchDisabled = false;
        once("search", "search enabled for installed");
      }
    }

    return next;
  }

  if (access.kind === "webpack")
    NX.elements(libraryElement);

  function findFolder(saved, current) {
    var best = null;
    var score = 0;

    if (!saved || typeof saved.length !== "number")
      return null;

    for (var i = 0; i < saved.length; i++) {
      var folder = saved[i];

      if (!folder || !folder.titles || typeof folder.titles.length !== "number")
        continue;

      if (folder.name === current.name)
        return folder;

      var shared = 0;

      for (var t = 0; t < folder.titles.length; t++)
        if (current.wanted[folder.titles[t]])
          shared++;

      if (shared > score) {
        score = shared;
        best = folder;
      }
    }

    return best;
  }

  g.__nexhenFoldersSync = function (saved, next) {
    version = next;
    folders = readFolders(saved);
    view = null;
    trace("sync", "sync to version " + next + ": " + NX.summary(folders));

    if (!active) {
      refresh();
      log("synced version " + next + ", " + folders.length + " folder(s)");

      return;
    }

    var folder = findFolder(saved, active);
    var titles = folder ? folder.titles : [];
    var wanted = {};
    var renamed = !!folder && folder.name !== active.name;

    for (var i = 0; i < titles.length; i++)
      if (!wanted[titles[i]])
        wanted[titles[i]] = i + 1;

    active.wanted = wanted;

    if (folder)
      active.name = folder.name;

    if (renamed && typeof g.setTimeout === "function") {
      var shown = active;

      shown.bump = 1;
      refresh();

      g.setTimeout(function () {
        shown.bump = 0;
        refresh();
      }, RENAME_REFRESH);
    } else {
      refresh();
    }

    log("synced version " + next + ", " + active.name + " has " +
        titles.length + " title(s), " + listeners.length + " list(s) refreshed");
  };

  if (instance && typeof g.setInterval === "function")
    g.setInterval(function () {
      if (g.console && g.console.log)
        g.console.log(SYNC_TAG + instance + " " + version);
    }, SYNC_INTERVAL);

  log("ready on " + access.kind + ", provider " +
      (providerPatched ? "patched" : "not patched") + ", accessor " +
      (accessorPatched ? "patched" : "waiting") + ", concept list " +
      (conceptPatched ? "tracked" : "waiting") + ", labels " +
      (labelsPatched ? "patched" : "unchanged"));
  trace("watching", "watching at start: " + NX.watching());

  if (typeof g.setTimeout === "function")
    g.setTimeout(function () {
      trace("watching", "watching after " + WATCH_REPORT + " ms: " +
                            NX.watching() + "; accessor " + accessorPatched +
                            ", concept " + conceptPatched + ", provider " +
                            providerPatched + ", labels " + labelsPatched +
                            ", " + listeners.length + " listener(s)");
    }, WATCH_REPORT);
})(typeof globalThis !== "undefined" ? globalThis : this);
