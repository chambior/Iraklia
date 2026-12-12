// Fichiers que le client garde d'une fois sur l'autre, comme en natif : sa session (serveur, salon,
// nom, jeton de place) et la disposition des fenêtres ImGui. Dans le navigateur, ils vivent dans
// IndexedDB : relus avant le démarrage du client, enregistrés régulièrement et en quittant la page.
// (Inclus dans le module par --pre-js : FS et IDBFS y sont accessibles.)
Module['preRun'] = Module['preRun'] || [];
Module['preRun'].push(function persistFiles() {
  var files = ['iraklia-session.json', 'imgui.ini'];
  FS.mkdir('/persist');
  FS.mount(IDBFS, {}, '/persist');
  addRunDependency('persist');
  FS.syncfs(true, function () {
    files.forEach(function (f) {
      try { FS.symlink('/persist/' + f, '/' + f); } catch (e) {}
    });
    removeRunDependency('persist');
  });
  var save = function () { FS.syncfs(false, function () {}); };
  setInterval(save, 3000);
  addEventListener('pagehide', save);
  addEventListener('visibilitychange', function () { if (document.hidden) save(); });
});
