// BACKROOMS — UM NÃO LUGAR
// AthenaEnv / PlayStation 2
// DATA deve ficar ao lado deste main.js:
// DATA/Menu, DATA/Texturas e DATA/Player/hand.

const SCREEN_W = 640;
const SCREEN_H = 448;
const font = new Font("default");

let page = "menu";
let menuIndex = 0;
let music = null;
let musicEnabled = true;
let background = null;
let notice = "";
let noticeFrames = 0;

const CELL = 8.0;
const WALL_H = 4.2;
const DOOR_HALF = 1.35;
const PLAYER_RADIUS = 0.32;
const MAZE_W = 6;
const MAZE_H = 6;

let maze = [];
let wallObject = null;
let floorObject = null;
let ceilingObject = null;
let ceilingLightObject = null;
let handOff = null;
let handOn = null;
let flashlightOn = false;
let lightId = null;

let playerX = 0;
let playerZ = 0;
let playerYaw = 0;
let playerPitch = 0;
let eyeHeight = 1.62;
let stamina = 100;
let jumpTimer = 0;
let jumpOffset = 0;
let gameReady = false;
let gameError = "";

const white = Color.new(255, 255, 255, 255);
const yellow = Color.new(255, 235, 150, 255);

try {
    background = new Image("DATA/Menu/menu_bg.bmp");
    background.width = SCREEN_W;
    background.height = SCREEN_H;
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
    font.outline = 1.0;
    font.outline_color = Color.new(0, 0, 0, 255);
    const size = font.getTextSize(text);
    font.print((SCREEN_W - size[0]) / 2, y, text);
}

function showNotice(text) {
    notice = text;
    noticeFrames = 150;
}

function drawMenuBackground() {
    // O AthenaEnv exige depth test desligado para desenho 2D.
    Screen.setParam(Screen.DEPTH_TEST_ENABLE, false);
    Screen.clear(Color.new(18, 16, 10, 255));
    if (background) background.draw(0, 0);
}

function drawMenu() {
    drawMenuBackground();
    centeredText(65, "BACKROOMS", 2.0, yellow);
    const options = ["INICIAR", "OPCOES", "CREDITOS"];
    for (let i = 0; i < options.length; i++) {
        const label = i === menuIndex ? "> " + options[i] + " <" : options[i];
        centeredText(205 + i * 48, label, 1.0,
            i === menuIndex ? yellow : white);
    }
    if (noticeFrames > 0) {
        centeredText(390, notice, 0.65, white);
        noticeFrames--;
    }
}

function drawOptions() {
    drawMenuBackground();
    centeredText(65, "OPCOES", 1.6, yellow);
    centeredText(205, "MUSICA: " + (musicEnabled ? "LIGADA" : "DESLIGADA"), 1.0, yellow);
    centeredText(275, "X: ALTERAR", 0.75, white);
    centeredText(320, "O: VOLTAR", 0.75, white);
}

function drawCredits() {
    drawMenuBackground();
    centeredText(65, "CREDITOS", 1.6, yellow);
    centeredText(205, "BACKROOMS - UM NAO LUGAR", 0.8, white);
    centeredText(245, "ATHENAENV / PS2", 0.8, white);
    centeredText(285, "APOIO: CHATGPT", 0.8, white);
    centeredText(350, "O: VOLTAR", 0.75, yellow);
}

function makeCell(r, c) {
    return { r: r, c: c, N: false, E: false, S: false, W: false, seen: false };
}

// Gera um labirinto conectado por DFS: todas as salas podem ser alcançadas.
function generateMaze() {
    maze = [];
    for (let r = 0; r < MAZE_H; r++) {
        maze[r] = [];
        for (let c = 0; c < MAZE_W; c++) maze[r][c] = makeCell(r, c);
    }

    const stack = [maze[0][0]];
    maze[0][0].seen = true;

    while (stack.length > 0) {
        const current = stack[stack.length - 1];
        const choices = [];
        if (current.r > 0 && !maze[current.r - 1][current.c].seen) choices.push(["N", maze[current.r - 1][current.c]]);
        if (current.c < MAZE_W - 1 && !maze[current.r][current.c + 1].seen) choices.push(["E", maze[current.r][current.c + 1]]);
        if (current.r < MAZE_H - 1 && !maze[current.r + 1][current.c].seen) choices.push(["S", maze[current.r + 1][current.c]]);
        if (current.c > 0 && !maze[current.r][current.c - 1].seen) choices.push(["W", maze[current.r][current.c - 1]]);

        if (choices.length === 0) {
            stack.pop();
        } else {
            const pick = choices[Math.floor(Math.random() * choices.length)];
            const dir = pick[0];
            const next = pick[1];
            current[dir] = true;
            if (dir === "N") next.S = true;
            if (dir === "E") next.W = true;
            if (dir === "S") next.N = true;
            if (dir === "W") next.E = true;
            next.seen = true;
            stack.push(next);
        }
    }

    // Algumas passagens extras deixam a exploração menos linear.
    for (let r = 0; r < MAZE_H; r++) {
        for (let c = 0; c < MAZE_W; c++) {
            if (c < MAZE_W - 1 && !maze[r][c].E && Math.random() < 0.16) {
                maze[r][c].E = true;
                maze[r][c + 1].W = true;
            }
            if (r < MAZE_H - 1 && !maze[r][c].S && Math.random() < 0.16) {
                maze[r][c].S = true;
                maze[r + 1][c].N = true;
            }
        }
    }
}

function addQuad(list, p0, p1, p2, p3, normal, color) {
    list.push({ points: [p0, p1, p2, p3], normal: normal, color: color });
}

function addWallZ(list, z, x1, x2, opening) {
    if (!opening) {
        addQuad(list, [x1,0,z], [x2,0,z], [x2,WALL_H,z], [x1,WALL_H,z], [0,0,1], [0.78,0.72,0.43]);
        return;
    }
    const mid = (x1 + x2) * 0.5;
    const left = mid - DOOR_HALF;
    const right = mid + DOOR_HALF;
    addQuad(list, [x1,0,z], [left,0,z], [left,WALL_H,z], [x1,WALL_H,z], [0,0,1], [0.78,0.72,0.43]);
    addQuad(list, [right,0,z], [x2,0,z], [x2,WALL_H,z], [right,WALL_H,z], [0,0,1], [0.78,0.72,0.43]);
    addQuad(list, [left,2.65,z], [right,2.65,z], [right,WALL_H,z], [left,WALL_H,z], [0,0,1], [0.78,0.72,0.43]);
}

function addWallX(list, x, z1, z2, opening) {
    if (!opening) {
        addQuad(list, [x,0,z1], [x,0,z2], [x,WALL_H,z2], [x,WALL_H,z1], [1,0,0], [0.78,0.72,0.43]);
        return;
    }
    const mid = (z1 + z2) * 0.5;
    const near = mid - DOOR_HALF;
    const far = mid + DOOR_HALF;
    addQuad(list, [x,0,z1], [x,0,near], [x,WALL_H,near], [x,WALL_H,z1], [1,0,0], [0.78,0.72,0.43]);
    addQuad(list, [x,0,far], [x,0,z2], [x,WALL_H,z2], [x,WALL_H,far], [1,0,0], [0.78,0.72,0.43]);
    addQuad(list, [x,2.65,near], [x,2.65,far], [x,WALL_H,far], [x,WALL_H,near], [1,0,0], [0.78,0.72,0.43]);
}

function worldX(c) { return (c - (MAZE_W - 1) * 0.5) * CELL; }
function worldZ(r) { return (r - (MAZE_H - 1) * 0.5) * CELL; }

function buildSurface(texturePath, quads, fallbackColor) {
    const positions = [];
    const normals = [];
    const texcoords = [];
    const colors = [];
    for (let q = 0; q < quads.length; q++) {
        const face = quads[q];
        const uv = [[0,1],[1,1],[1,0],[0,0]];
        const order = [0,1,2,0,2,3];
        for (let i = 0; i < 6; i++) {
            const k = order[i];
            const p = face.points[k];
            positions.push(p[0], p[1], p[2], 1.0);
            normals.push(face.normal[0], face.normal[1], face.normal[2], 1.0);
            texcoords.push(uv[k][0], uv[k][1], 1.0, 1.0);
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
    return new RenderObject(data);
}

function buildWorld() {
    generateMaze();

    const walls = [];
    const floors = [];
    const ceilings = [];
    const ceilingLights = [];

    for (let r = 0; r < MAZE_H; r++) {
        for (let c = 0; c < MAZE_W; c++) {
            const cell = maze[r][c];
            const x1 = worldX(c) - CELL * 0.5;
            const x2 = worldX(c) + CELL * 0.5;
            const z1 = worldZ(r) - CELL * 0.5;
            const z2 = worldZ(r) + CELL * 0.5;

            addQuad(floors, [x1,0,z1], [x2,0,z1], [x2,0,z2], [x1,0,z2], [0,1,0], [0.4,0.33,0.2]);
            addQuad(ceilings, [x1,WALL_H,z2], [x2,WALL_H,z2], [x2,WALL_H,z1], [x1,WALL_H,z1], [0,-1,0], [0.75,0.72,0.58]);
            addQuad(ceilingLights,
                [worldX(c)-1.15,WALL_H-0.015,worldZ(r)-0.35],
                [worldX(c)+1.15,WALL_H-0.015,worldZ(r)-0.35],
                [worldX(c)+1.15,WALL_H-0.015,worldZ(r)+0.35],
                [worldX(c)-1.15,WALL_H-0.015,worldZ(r)+0.35],
                [0,-1,0], [1.0,0.96,0.75]);

            // Cada parede interna é criada uma única vez. As conexões viram portas.
            if (r === 0) addWallZ(walls, z1, x1, x2, false);
            else addWallZ(walls, z1, x1, x2, cell.N);
            if (c === 0) addWallX(walls, x1, z1, z2, false);
            else addWallX(walls, x1, z1, z2, cell.W);

            // Fecha somente o contorno externo do labirinto.
            if (r === MAZE_H - 1) addWallZ(walls, z2, x1, x2, false);
            if (c === MAZE_W - 1) addWallX(walls, x2, z1, z2, false);
        }
    }

    wallObject = buildSurface("DATA/Texturas/wall_paper.bmp", walls, [0.78,0.72,0.43]);
    floorObject = buildSurface("DATA/Texturas/floor_carpet.bmp", floors, [0.4,0.33,0.2]);
    ceilingObject = buildSurface("DATA/Texturas/ceiling_tile.bmp", ceilings, [0.75,0.72,0.58]);
    ceilingLightObject = buildSurface("DATA/Texturas/ceiling_light.bmp", ceilingLights, [1.0,0.96,0.75]);

    handOff = new Image("DATA/Player/hand/linternOff.bmp");
    handOn = new Image("DATA/Player/hand/linternOn.bmp");
    handOff.width = 300;
    handOff.height = 300;
    handOn.width = 300;
    handOn.height = 300;
}

function startGame() {
    if (gameReady) {
        page = "game";
        return;
    }
    try {
        const mode = Screen.getMode();
        mode.zbuffering = true;
        mode.psmz = Screen.Z16S;
        Screen.setMode(mode);

        Render.init();
        Render.setView(72.0, 0.1, 500.0);
        Camera.type(Camera.LOOKAT);

        buildWorld();

        playerX = worldX(0);
        playerZ = worldZ(0);
        playerYaw = 0.0;
        playerPitch = 0.0;
        stamina = 100;
        flashlightOn = false;

        lightId = Lights.new();
        Lights.set(lightId, Lights.DIRECTION, 0.0, -0.7, -1.0);
        Lights.set(lightId, Lights.AMBIENT, 0.10, 0.09, 0.055);
        Lights.set(lightId, Lights.DIFFUSE, 0.12, 0.11, 0.07);
        Lights.set(lightId, Lights.SPECULAR, 0.05, 0.05, 0.04);

        gameReady = true;
        page = "game";
    } catch (e) {
        gameError = String(e);
        showNotice("ERRO: " + gameError);
        page = "menu";
    }
}

function cellAt(x, z) {
    const c = Math.floor((x + (MAZE_W * CELL * 0.5)) / CELL);
    const r = Math.floor((z + (MAZE_H * CELL * 0.5)) / CELL);
    if (r < 0 || r >= MAZE_H || c < 0 || c >= MAZE_W) return null;
    return { r: r, c: c, localX: x - (worldX(c) - CELL * 0.5), localZ: z - (worldZ(r) - CELL * 0.5) };
}

function canStandAt(x, z) {
    const p = cellAt(x, z);
    if (!p) return false;
    const cell = maze[p.r][p.c];
    const door = DOOR_HALF - PLAYER_RADIUS;
    if (p.localX < PLAYER_RADIUS && (!cell.W || Math.abs(p.localZ - CELL * 0.5) > door)) return false;
    if (p.localX > CELL - PLAYER_RADIUS && (!cell.E || Math.abs(p.localZ - CELL * 0.5) > door)) return false;
    if (p.localZ < PLAYER_RADIUS && (!cell.N || Math.abs(p.localX - CELL * 0.5) > door)) return false;
    if (p.localZ > CELL - PLAYER_RADIUS && (!cell.S || Math.abs(p.localX - CELL * 0.5) > door)) return false;
    return true;
}

function updateLighting() {
    if (lightId === null) return;
    const dx = Math.sin(playerYaw);
    const dz = -Math.cos(playerYaw);
    Lights.set(lightId, Lights.DIRECTION, dx, -0.35 + playerPitch * 0.25, dz);
    if (flashlightOn) {
        Lights.set(lightId, Lights.AMBIENT, 0.20, 0.18, 0.11);
        Lights.set(lightId, Lights.DIFFUSE, 0.75, 0.68, 0.42);
        Lights.set(lightId, Lights.SPECULAR, 0.18, 0.16, 0.10);
    } else {
        Lights.set(lightId, Lights.AMBIENT, 0.055, 0.05, 0.03);
        Lights.set(lightId, Lights.DIFFUSE, 0.08, 0.07, 0.04);
        Lights.set(lightId, Lights.SPECULAR, 0.02, 0.02, 0.01);
    }
}

function updateGame(pad) {
    const turnX = (Math.abs(pad.rx) > 25 ? pad.rx : 0) / 2048.0;
    const turnY = (Math.abs(pad.ry) > 25 ? pad.ry : 0) / 2048.0;
    playerYaw += turnX * 0.035;
    playerPitch += turnY * 0.025;
    if (playerPitch > 0.75) playerPitch = 0.75;
    if (playerPitch < -0.75) playerPitch = -0.75;

    if (pad.justPressed(Pads.L1)) flashlightOn = !flashlightOn;

    const forwardInput = -(Math.abs(pad.ly) > 25 ? pad.ly : 0) / 4096.0;
    const sideInput = (Math.abs(pad.lx) > 25 ? pad.lx : 0) / 4096.0;
    const moving = Math.abs(forwardInput) + Math.abs(sideInput) > 0.02;
    const sprinting = pad.pressed(Pads.R1) && moving && stamina > 0.5;
    let speed = sprinting ? 0.105 : 0.065;

    if (sprinting) stamina -= 0.38;
    else if (stamina < 100) stamina += 0.16;
    if (stamina < 0) stamina = 0;
    if (stamina > 100) stamina = 100;

    const fx = Math.sin(playerYaw);
    const fz = -Math.cos(playerYaw);
    const sx = Math.cos(playerYaw);
    const sz = Math.sin(playerYaw);
    const nextX = playerX + (fx * forwardInput + sx * sideInput) * speed;
    const nextZ = playerZ + (fz * forwardInput + sz * sideInput) * speed;

    if (canStandAt(nextX, playerZ)) playerX = nextX;
    if (canStandAt(playerX, nextZ)) playerZ = nextZ;

    if (pad.justPressed(Pads.CROSS) && jumpTimer <= 0) jumpTimer = 22;
    if (jumpTimer > 0) {
        jumpOffset = Math.sin((22 - jumpTimer) / 22.0 * Math.PI) * 0.55;
        jumpTimer--;
    } else {
        jumpOffset = 0;
    }

    eyeHeight = pad.pressed(Pads.L3) ? 1.08 : 1.62;
    updateLighting();
}

function drawGame() {
    Screen.clear(Color.new(12, 11, 7, 255));
    Render.begin();

    Camera.position(playerX, eyeHeight + jumpOffset, playerZ);
    Camera.target(
        playerX + Math.sin(playerYaw) * 8.0,
        eyeHeight + jumpOffset + playerPitch * 5.0,
        playerZ - Math.cos(playerYaw) * 8.0
    );
    Camera.update();

    if (wallObject) wallObject.render();
    if (floorObject) floorObject.render();
    if (ceilingObject) ceilingObject.render();
    if (ceilingLightObject) ceilingLightObject.render();

    Screen.setParam(Screen.DEPTH_TEST_ENABLE, false);

    // A imagem da mão fica por cima da cena, como numa visão em primeira pessoa.
    if (flashlightOn && handOn) handOn.draw(340, 175);
    else if (handOff) handOff.draw(340, 175);

    font.scale = 0.65;
    font.color = white;
    font.print(12, 12, "NIVEL 0 - BACKROOMS");
    font.scale = 0.55;
    font.print(12, 32, "L1: LANTERNA  |  R1: CORRER  |  L3: AGACHAR  |  X: PULAR");
    font.print(12, 414, "STAMINA");
    Draw.rect(92, 416, 130, 10, Color.new(45, 40, 25, 220));
    Draw.rect(92, 416, 130 * (stamina / 100), 10, Color.new(225, 190, 75, 255));
    font.print(520, 414, flashlightOn ? "LANTERNA ON" : "LANTERNA OFF");
}

function updateMenu(pad) {
    if (pad.justPressed(Pads.UP)) menuIndex = (menuIndex + 2) % 3;
    if (pad.justPressed(Pads.DOWN)) menuIndex = (menuIndex + 1) % 3;
    if (pad.justPressed(Pads.CROSS)) {
        if (menuIndex === 0) startGame();
        else if (menuIndex === 1) page = "options";
        else page = "credits";
    }
}

function updateOptions(pad) {
    if (pad.justPressed(Pads.CROSS)) {
        musicEnabled = !musicEnabled;
        if (music) {
            if (musicEnabled) Sound.resume(music);
            else Sound.pause(music);
        }
    }
    if (pad.justPressed(Pads.CIRCLE)) page = "menu";
}

function updateCredits(pad) {
    if (pad.justPressed(Pads.CIRCLE) || pad.justPressed(Pads.CROSS)) page = "menu";
}

const pad = Pads.get();
Screen.display(function () {
    pad.update();
    if (page === "menu") {
        updateMenu(pad);
        drawMenu();
    } else if (page === "options") {
        updateOptions(pad);
        drawOptions();
    } else if (page === "credits") {
        updateCredits(pad);
        drawCredits();
    } else if (page === "game") {
        updateGame(pad);
        drawGame();
    }
});
