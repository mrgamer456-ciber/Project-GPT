// BACKROOMS — menu e primeira sala 3D (AthenaEnv / PS2)
// Recursos externos esperados:
// DATA/Menu/menu_bg.bmp
// DATA/Menu/Main.wav
// DATA/Texturas/wall_paper.bmp
// DATA/Texturas/floor_carpet.bmp
// DATA/Texturas/ceiling_tile.bmp

const SCREEN_W = 640;
const SCREEN_H = 448;

const font = new Font("default");
font.color = Color.new(255, 255, 255, 255);

let background = null;
let music = null;
let musicEnabled = true;
let menuIndex = 0;
let page = "menu";
let notice = "";
let noticeFrames = 0;

let gameStarted = false;
let gameError = "";
let wallObject = null;
let floorObject = null;
let ceilingObject = null;

try {
    background = new Image("DATA/Menu/menu_bg.bmp");
    background.width = SCREEN_W;
    background.height = SCREEN_H;
    background.color = Color.new(255, 255, 255, 255);
} catch (e) {
    background = null;
}

try {
    music = Sound.load("DATA/Menu/Main.wav");
    Sound.setVolume(70);
    Sound.repeat(true);
    Sound.play(music);
} catch (e) {
    music = null;
    musicEnabled = false;
}

function centeredText(y, text, scale, color) {
    font.scale = scale;
    font.color = color;
    const size = font.getTextSize(text);
    font.print((SCREEN_W - size[0] * scale) / 2, y, text);
}

function showNotice(text) {
    notice = text;
    noticeFrames = 150;
}

function drawMenuBackground() {
    if (background) background.draw(0, 0);
    else Screen.clear(Color.new(35, 31, 20, 255));
}

function drawMenu() {
    drawMenuBackground();
    centeredText(65, "BACKROOMS", 2.0, Color.new(255, 245, 190, 255));

    const options = ["INICIAR", "OPCOES", "CREDITOS"];
    for (let i = 0; i < options.length; i++) {
        const selected = (i === menuIndex);
        const label = selected ? "> " + options[i] + " <" : options[i];
        centeredText(205 + i * 48, label, 1.0,
            selected ? Color.new(255, 230, 90, 255) : Color.new(255, 255, 255, 255));
    }

    if (noticeFrames > 0) {
        centeredText(390, notice, 0.65, Color.new(255, 255, 255, 255));
        noticeFrames--;
    }
}

function drawOptions() {
    drawMenuBackground();
    centeredText(65, "OPCOES", 1.6, Color.new(255, 245, 190, 255));
    centeredText(205, "MUSICA: " + (musicEnabled ? "LIGADA" : "DESLIGADA"),
        1.0, Color.new(255, 230, 90, 255));
    centeredText(275, "X: ALTERAR", 0.75, Color.new(255, 255, 255, 255));
    centeredText(320, "O: VOLTAR", 0.75, Color.new(255, 255, 255, 255));
}

function drawCredits() {
    drawMenuBackground();
    centeredText(65, "CREDITOS", 1.6, Color.new(255, 245, 190, 255));
    centeredText(205, "BACKROOMS PS2", 0.9, Color.new(255, 255, 255, 255));
    centeredText(245, "DESENVOLVIDO COM ATHENAENV", 0.7, Color.new(255, 255, 255, 255));
    centeredText(285, "APOIO: CHATGPT", 0.7, Color.new(255, 255, 255, 255));
    centeredText(350, "O: VOLTAR", 0.75, Color.new(255, 230, 90, 255));
}

// Monta uma malha texturizada usando triangulos e a API 3D do AthenaEnv.
function makeTexturedSurface(texturePath, quads, fallbackColor) {
    const positions = [];
    const normals = [];
    const texcoords = [];
    const colors = [];

    for (let q = 0; q < quads.length; q++) {
        const face = quads[q];
        const points = face.points;
        const uv = [[0, 1], [1, 1], [1, 0], [0, 0]];
        const order = [0, 1, 2, 0, 2, 3];

        for (let i = 0; i < order.length; i++) {
            const p = points[order[i]];
            positions.push(p[0], p[1], p[2], 1.0);
            normals.push(face.normal[0], face.normal[1], face.normal[2], 1.0);
            texcoords.push(uv[order[i]][0], uv[order[i]][1], 1.0, 1.0);
            colors.push(fallbackColor[0], fallbackColor[1], fallbackColor[2], 1.0);
        }
    }

    const texture = new Image(texturePath);
    const vertices = Render.vertexList(
        new Float32Array(positions),
        new Float32Array(normals),
        new Float32Array(texcoords),
        new Float32Array(colors),
        undefined,
        undefined,
        { shareBuffers: true }
    );

    const data = new RenderData(vertices, texture);
    data.face_culling = Render.CULL_FACE_NONE;
    const object = new RenderObject(data);
    return object;
}

function startGame() {
    if (gameStarted) return;

    try {
        const mode = Screen.getMode();
        mode.zbuffering = true;
        mode.psmz = Screen.Z16S;
        Screen.setMode(mode);

        Render.init();
        Render.setView(70.0, 0.1, 1000.0);
        Camera.type(Camera.LOOKAT);
        Camera.position(0.0, 1.6, 6.0);
        Camera.target(0.0, 1.6, -6.0);

        // Primeira sala: paredes, piso e teto do corredor amarelo.
        const walls = [
            { points: [[-8, 0, -12], [8, 0, -12], [8, 5, -12], [-8, 5, -12]], normal: [0, 0, 1] },
            { points: [[-8, 0, 0], [-8, 0, -12], [-8, 5, -12], [-8, 5, 0]], normal: [1, 0, 0] },
            { points: [[8, 0, -12], [8, 0, 0], [8, 5, 0], [8, 5, -12]], normal: [-1, 0, 0] }
        ];
        const floor = [
            { points: [[-8, 0, 0], [8, 0, 0], [8, 0, -12], [-8, 0, -12]], normal: [0, 1, 0] }
        ];
        const ceiling = [
            { points: [[-8, 5, -12], [8, 5, -12], [8, 5, 0], [-8, 5, 0]], normal: [0, -1, 0] }
        ];

        wallObject = makeTexturedSurface("DATA/Texturas/wall_paper.bmp", walls, [0.78, 0.72, 0.43]);
        floorObject = makeTexturedSurface("DATA/Texturas/floor_carpet.bmp", floor, [0.38, 0.31, 0.20]);
        ceilingObject = makeTexturedSurface("DATA/Texturas/ceiling_tile.bmp", ceiling, [0.75, 0.72, 0.57]);

        gameStarted = true;
        page = "game";
    } catch (e) {
        gameError = String(e);
        showNotice("ERRO AO INICIAR: " + gameError);
        page = "menu";
    }
}

function drawGame() {
    Screen.clear(Color.new(20, 18, 12, 255));
    Render.begin();
    Camera.update();

    if (wallObject) wallObject.render();
    if (floorObject) floorObject.render();
    if (ceilingObject) ceilingObject.render();

    font.scale = 0.55;
    font.color = Color.new(255, 255, 255, 220);
    font.print(12, 12, "BACKROOMS");
}

function updateMenu() {
    if (Pads.justPressed(Pads.UP)) {
        menuIndex = (menuIndex + 2) % 3;
    }
    if (Pads.justPressed(Pads.DOWN)) {
        menuIndex = (menuIndex + 1) % 3;
    }

    if (Pads.justPressed(Pads.CROSS)) {
        if (menuIndex === 0) {
            startGame();
        } else if (menuIndex === 1) {
            page = "options";
        } else if (menuIndex === 2) {
            page = "credits";
        }
    }
}

function updateOptions() {
    if (Pads.justPressed(Pads.CROSS)) {
        musicEnabled = !musicEnabled;
        if (music) {
            if (musicEnabled) Sound.resume(music);
            else Sound.pause(music);
        }
    }
    if (Pads.justPressed(Pads.CIRCLE)) {
        page = "menu";
    }
}

function updateCredits() {
    if (Pads.justPressed(Pads.CIRCLE) || Pads.justPressed(Pads.CROSS)) {
        page = "menu";
    }
}

Screen.display(function () {
    Pads.update();

    if (page === "menu") {
        updateMenu();
        drawMenu();
    } else if (page === "options") {
        updateOptions();
        drawOptions();
    } else if (page === "credits") {
        updateCredits();
        drawCredits();
    } else if (page === "game") {
        drawGame();
    }
});
