// Headless test harness for running the engine under node.js.
// The game folder named by the SURREAL_GAME_DIR environment variable is mounted at /game.
Module["preRun"] = Module["preRun"] || [];
Module["preRun"].push(function () {
	var gameDir = process.env["SURREAL_GAME_DIR"];
	if (gameDir) {
		FS.mkdir("/game");
		FS.mount(NODEFS, { root: gameDir }, "/game");
	}
});
