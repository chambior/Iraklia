// Files the client keeps from one run to the next, as in native: its session (server, lobby,
// name, seat token), its preferences (F1 menu: sound, toasts, display) and the layout of the
// ImGui windows. Any new file of this kind in main.cpp must be added to `files`. In the browser they live in
// IndexedDB, each in its own mount point: read back before the client starts, then saved one
// by one when they have changed. So a tab that only changes its ImGui windows does not push its
// old session over the one another tab has just saved.
// (Included in the module by --pre-js: FS and IDBFS are accessible there.)
Module['preRun'] = Module['preRun'] || [];
Module['preRun'].push(function persistFiles() {
  var files = {
    'iraklia-session.json': '/persist-session',
    'iraklia-prefs.json': '/persist-prefs',
    'imgui.ini': '/persist-imgui'
  };
  var last = {};
  var read = function (f) {
    try { return FS.readFile(files[f] + '/' + f, { encoding: 'utf8' }); } catch (e) { return null; }
  };
  Object.keys(files).forEach(function (f) {
    FS.mkdir(files[f]);
    FS.mount(IDBFS, {}, files[f]);
  });
  addRunDependency('persist');
  FS.syncfs(true, function () {
    Object.keys(files).forEach(function (f) {
      last[f] = read(f);
      try { FS.symlink(files[f] + '/' + f, '/' + f); } catch (e) {}
    });
    removeRunDependency('persist');
  });
  var save = function () {
    Object.keys(files).forEach(function (f) {
      var now = read(f);
      if (now === last[f]) return;
      last[f] = now;
      IDBFS.syncfs(FS.lookupPath(files[f]).node.mount, false, function () {});
    });
  };
  setInterval(save, 2000);
  addEventListener('pagehide', save);
  addEventListener('visibilitychange', function () { if (document.hidden) save(); });
});
