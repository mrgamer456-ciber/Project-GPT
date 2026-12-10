// BACKROOMS — menu inicial para AthenaEnv (PS2)
// Recursos externos esperados:
// DATA/menu_bg.bmp
// DATA/Main.wav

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

// Carrega os recursos sem impedir que o menu abra caso algum arquivo falte.
try {
    background = new Image("DATA/menu_bg.bmp");
    background.width = SCREEN_W;
    background.height = SCREEN_H;
    background.color = Color.new(255, 255, 255, 255);
} catch (e) {
    background = null;
}

try {
    music = Sound.load("DATA/Main.wav");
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

function drawMenu() {
    if (background) {
        background.draw(0, 0);
    } else {
        Screen.clear(Color.new(35, 31, 20, 255));
    }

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
    if (background) background.draw(0, 0);
    else Screen.clear(Color.new(35, 31, 20, 255));

    centeredText(65, "OPCOES", 1.6, Color.new(255, 245, 190, 255));
    centeredText(205, "MUSICA: " + (musicEnabled ? "LIGADA" : "DESLIGADA"),
        1.0, Color.new(255, 230, 90, 255));
    centeredText(275, "X: ALTERAR", 0.75, Color.new(255, 255, 255, 255));
    centeredText(320, "O: VOLTAR", 0.75, Color.new(255, 255, 255, 255));
}

function drawCredits() {
    if (background) background.draw(0, 0);
    else Screen.clear(Color.new(35, 31, 20, 255));

    centeredText(65, "CREDITOS", 1.6, Color.new(255, 245, 190, 255));
    centeredText(205, "BACKROOMS PS2", 0.9, Color.new(255, 255, 255, 255));
    centeredText(245, "DESENVOLVIDO COM ATHENAENV", 0.7, Color.new(255, 255, 255, 255));
    centeredText(285, "APOIO: CHATGPT", 0.7, Color.new(255, 255, 255, 255));
    centeredText(350, "O: VOLTAR", 0.75, Color.new(255, 230, 90, 255));
}

function updateMenu(pad) {
    // justPressed responde no primeiro quadro do toque: sem atraso artificial.
    if (Pads.justPressed(Pads.UP)) {
        menuIndex = (menuIndex + 2) % 3;
    }
    if (Pads.justPressed(Pads.DOWN)) {
        menuIndex = (menuIndex + 1) % 3;
    }

    if (Pads.justPressed(Pads.CROSS)) {
        if (menuIndex === 0) {
            // Por enquanto, só confirma a seleção. A próxima etapa será criar o jogo.
            showNotice("JOGO EM CONSTRUCAO");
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
            if (musicEnabled) {
                Sound.resume(music);
            } else {
                Sound.pause(music);
            }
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

// Screen.display cuida do ciclo de desenho e da atualização da tela.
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
    }
});
