// Fichiers que le client garde d'une fois sur l'autre, comme en natif : sa session (serveur, salon,
// nom, jeton de place), ses préférences (menu F1 : son, toasts, affichage) et la disposition des
// fenêtres ImGui. Un nouveau fichier de ce genre dans main.cpp doit être ajouté à `files`. Dans le navigateur, ils vivent dans
// IndexedDB, chacun dans son propre point de montage : relus avant le démarrage du client, puis
// enregistrés un par un quand ils ont changé. Un onglet qui ne modifie que ses fenêtres ImGui ne
// repousse donc pas son ancienne session par-dessus celle qu'un autre onglet vient d'enregistrer.
// (Inclus dans le module par --pre-js : FS et IDBFS y sont accessibles.)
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
