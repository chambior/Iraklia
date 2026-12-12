// Fichiers que le client garde d'une fois sur l'autre, comme en natif : sa session (serveur, salon,
// nom, jeton de place) et la disposition des fenêtres ImGui. Dans le navigateur, ils vivent dans
// IndexedDB : relus avant le démarrage du client, puis enregistrés quand ils ont changé (un onglet
// resté ouvert sans rien modifier n'écrase pas ce qu'un autre onglet vient d'enregistrer).
// (Inclus dans le module par --pre-js : FS et IDBFS y sont accessibles.)
Module['preRun'] = Module['preRun'] || [];
Module['preRun'].push(function persistFiles() {
  var files = ['iraklia-session.json', 'imgui.ini'];
  var last = {};
  var read = function (f) {
    try { return FS.readFile('/persist/' + f, { encoding: 'utf8' }); } catch (e) { return null; }
  };
  FS.mkdir('/persist');
  FS.mount(IDBFS, {}, '/persist');
  addRunDependency('persist');
  FS.syncfs(true, function () {
    files.forEach(function (f) {
      last[f] = read(f);
      try { FS.symlink('/persist/' + f, '/' + f); } catch (e) {}
    });
    removeRunDependency('persist');
  });
  var save = function () {
    var changed = false;
    files.forEach(function (f) {
      var now = read(f);
      if (now !== last[f]) { last[f] = now; changed = true; }
    });
    if (changed) FS.syncfs(false, function () {});
  };
  setInterval(save, 2000);
  addEventListener('pagehide', save);
  addEventListener('visibilitychange', function () { if (document.hidden) save(); });
});
