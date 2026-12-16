/*
 * Enduro - jogo de motocross contra o tempo inspirado no clássico Atari Enduro
 * Feito em C puro com Win32 API (sem dependências externas)
 *
 * Compilar (MinGW gcc):
 *   gcc -O2 -o enduro.exe enduro.c -lgdi32 -luser32 -mwindows -lm
 *
 * Controles:
 *   Seta para cima / W / Espaco - acelerar
 *   Seta para baixo / S - frear
 *   Seta esquerda/direita ou A/D - inclinar o piloto no ar
 *   Esc - sair
 */

#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define SCREEN_W 960
#define SCREEN_H 540
#define GROUND_BASE 400.0f

/* ---------- terreno ---------- */

#define TERRAIN_STEP 4
#define TERRAIN_LEN 60000          /* px de fase */
#define TERRAIN_N (TERRAIN_LEN / TERRAIN_STEP)

static float terrain[TERRAIN_N];
static float ampFactor(int idx) {
    /* dificuldade cresce com a distancia */
    float d = (float)idx * TERRAIN_STEP / 50.0f; /* metros */
    return 1.0f + d / 4000.0f;
}

static float noise1(float x) {
    /* ruido suave deterministico */
    return sinf(x * 0.011f) * 0.55f + sinf(x * 0.023f + 1.7f) * 0.3f
         + sinf(x * 0.047f + 0.4f) * 0.15f;
}

static void genTerrain(void) {
    for (int i = 0; i < TERRAIN_N; i++) {
        float x = (float)i * TERRAIN_STEP;
        float a = ampFactor(i);
        float y = GROUND_BASE
                + noise1(x) * 45.0f * a
                + sinf(x * 0.0035f) * 35.0f * a;
        /* aclives longos estilo enduro */
        terrain[i] = y;
    }
    /* suaviza */
    for (int pass = 0; pass < 3; pass++) {
        for (int i = 1; i < TERRAIN_N - 1; i++)
            terrain[i] = (terrain[i-1] + terrain[i]*2 + terrain[i+1]) / 4.0f;
    }
}

static float heightAt(float x) {
    if (x < 0) return terrain[0];
    if (x >= TERRAIN_LEN - TERRAIN_STEP) return terrain[TERRAIN_N - 1];
    int i = (int)(x / TERRAIN_STEP);
    float f = (x - i * TERRAIN_STEP) / TERRAIN_STEP;
    return terrain[i] * (1 - f) + terrain[i + 1] * f;
}

static float slopeAt(float x) {
    return (heightAt(x + 8) - heightAt(x - 8)) / 16.0f;
}

/* ---------- obstáculos ---------- */

typedef struct { float x, y, w, h; int type; } Obstacle;
/* type 0=pedra 1=tronco 2=cerca 3=arvore */

static Obstacle obstacles[400];
static int nObstacles;

static unsigned rngState = 12345;
static unsigned rnd(void) {
    rngState = rngState * 1103515245u + 12345u;
    return (rngState >> 16) & 0x7FFF;
}

static void genObstacles(void) {
    nObstacles = 0;
    float x = 3000;
    while (x < TERRAIN_LEN - 500 && nObstacles < 400) {
        int type = rnd() % 4;
        /* mais perto com o tempo */
        float gap = 500 + (rnd() % 500) - (float)(x / TERRAIN_LEN) * 200;
        if (gap < 320) gap = 320;
        x += gap;
        if (nObstacles < 400) {
            obstacles[nObstacles].x = x;
            obstacles[nObstacles].type = type;
            float gy = heightAt(x);
            switch (type) {
                case 0: obstacles[nObstacles].w = 30; obstacles[nObstacles].h = 26; obstacles[nObstacles].y = gy - 26; break;
                case 1: obstacles[nObstacles].w = 60; obstacles[nObstacles].h = 18; obstacles[nObstacles].y = gy - 18; break;
                case 2: obstacles[nObstacles].w = 50; obstacles[nObstacles].h = 34; obstacles[nObstacles].y = gy - 34; break;
                default: obstacles[nObstacles].w = 20; obstacles[nObstacles].h = 70; obstacles[nObstacles].y = gy - 70; break;
            }
            nObstacles++;
        }
    }
}

/* ---------- jogador ---------- */

#define BIKE_W 44
#define BIKE_H 26

typedef struct {
    float x, y;          /* posicao (ponto de contato traseiro) */
    float speed;         /* px/frame */
    float vy;            /* velocidade vertical no ar */
    int airborne;
    float lean;          /* inclinacao do piloto -1..1 */
    float crashTimer;    /* >0 = crashed */
    float wheelRot;
} Bike;

static Bike bike;
static float camX;
static int gameState; /* 0 jogando 1 crash 2 gameover */
static float crashTime, timePenalty, raceTime;
static int distance, bestDist;
static DWORD lastTick;

static void resetBike(void) {
    bike.x = 100;
    bike.y = heightAt(100);
    bike.speed = 2.0f;
    bike.vy = 0;
    bike.airborne = 0;
    bike.lean = 0;
    bike.crashTimer = 0;
    bike.wheelRot = 0;
    camX = 0;
    raceTime = 0;
    timePenalty = 0;
}

static int overlap(float ax, float ay, float aw, float ah,
                   float bx, float by, float bw, float bh) {
    return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
}

static void crash(void) {
    if (bike.crashTimer > 0) return;
    bike.crashTimer = 1;
    gameState = 1;
    crashTime = 0;
    timePenalty += 3.0f;
}

/* ---------- atualização ---------- */

static void updateBike(void) {
    int gas   = (GetAsyncKeyState(VK_UP)   || GetAsyncKeyState('W') || GetAsyncKeyState(VK_SPACE)) ? 1 : 0;
    int brake = (GetAsyncKeyState(VK_DOWN) || GetAsyncKeyState('S')) ? 1 : 0;
    int left  = (GetAsyncKeyState(VK_LEFT) || GetAsyncKeyState('A')) ? 1 : 0;
    int right = (GetAsyncKeyState(VK_RIGHT)|| GetAsyncKeyState('D')) ? 1 : 0;

    if (bike.crashTimer > 0) {
        crashTime += 1.0f / 60.0f;
        bike.speed *= 0.9f;
        if (crashTime > 2.2f) {
            /* ressurge */
            bike.crashTimer = 0;
            bike.speed = 1.5f;
            bike.y = heightAt(bike.x);
            bike.vy = 0;
            bike.airborne = 0;
            bike.lean = 0;
            gameState = 0;
        }
        raceTime += 1.0f / 60.0f;
        return;
    }

    /* o terreno puxa a velocidade: descida (sl>0) empurra, subida (sl<0) freia.
       desaceleracao proporcional a inclinacao (independe da velocidade) */
    float sl = slopeAt(bike.x);
    bike.speed += sl * 0.38f;
    bike.speed -= bike.speed * 0.012f; /* arrasto */

    if (gas)   bike.speed += 0.28f;
    else       bike.speed -= 0.05f;             /* motor desligado: desacelera */
    if (brake) bike.speed -= 0.5f;

    if (bike.speed < 0) bike.speed = 0;
    float maxSpeed = 11.0f + distance / 8000.0f;
    if (bike.speed > maxSpeed) bike.speed = maxSpeed;

    /* piloto */
    if (left)  bike.lean -= 0.05f;
    if (right) bike.lean += 0.05f;
    /* centro automático suave */
    bike.lean *= 0.98f;
    if (bike.lean > 1) bike.lean = 1;
    if (bike.lean < -1) bike.lean = -1;

    bike.x += bike.speed;
    bike.wheelRot += bike.speed * 0.3f;

    float groundY = heightAt(bike.x);

    if (!bike.airborne) {
        /* se o terreno despenca mais rapido que a moto acompanha, decola */
        float dy = groundY - bike.y;   /* >0 = terreno caiu, <0 = terreno subiu */
        if (dy > bike.speed * 0.5f + 1.5f) {
            bike.airborne = 1;
            /* herda a velocidade vertical do solo (subindo = vy negativo) */
            bike.vy = slopeAt(bike.x - bike.speed) * bike.speed;
        } else {
            bike.vy = dy;
            bike.y = groundY;
        }
    }

    if (bike.airborne) {
        bike.vy += 0.55f; /* gravidade */
        bike.y += bike.vy;
        if (bike.y >= groundY && bike.vy > 0) {
            /* pouso */
            float impact = bike.vy - sl * bike.speed;
            float badLean = fabsf(bike.lean - sl * 2.0f);
            bike.y = groundY;
            bike.airborne = 0;
            bike.vy = 0;
            if (impact > 9.0f || (impact > 5.0f && badLean > 0.6f)) {
                crash();
            }
        }
    }

    /* fim da fase */
    if (bike.x >= TERRAIN_LEN - 200) {
        distance = (int)((bike.x) / 50);
        gameState = 2;
    }

    /* obstáculos */
    for (int i = 0; i < nObstacles; i++) {
        Obstacle *o = &obstacles[i];
        if (o->x + o->w < bike.x - 60 || o->x > bike.x + 80) continue;
        /* caixa da moto (aprox): rodas + quadro */
        if (overlap(bike.x - 10, bike.y - 34, BIKE_W + 10, BIKE_H + 30,
                    o->x, o->y, o->w, o->h)) {
            crash();
            break;
        }
    }

    /* camera */
    float target = bike.x - SCREEN_W * 0.35f;
    if (target < 0) target = 0;
    camX += (target - camX) * 0.12f;

    distance = (int)(bike.x / 50);
    if (distance > bestDist) bestDist = distance;
    raceTime += 1.0f / 60.0f;
}

static void gameLogic(void) {
    if (gameState == 0 || gameState == 1) {
        updateBike();
    }
    if (gameState == 2 && GetAsyncKeyState(VK_RETURN)) {
        genTerrain(); genObstacles();
        resetBike();
        bestDist = 0;
        gameState = 0;
    }
    if (GetAsyncKeyState(VK_ESCAPE)) PostQuitMessage(0);
}

/* ---------- desenho ---------- */

static void rect(HDC hdc, int x, int y, int w, int h, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    RECT r = { x, y, x + w, y + h };
    FillRect(hdc, &r, b);
    DeleteObject(b);
}

static void line(HDC hdc, int x1, int y1, int x2, int y2, COLORREF c, int th) {
    HPEN p = CreatePen(PS_SOLID, th, c);
    HPEN old = (HPEN)SelectObject(hdc, p);
    MoveToEx(hdc, x1, y1, NULL);
    LineTo(hdc, x2, y2);
    SelectObject(hdc, old);
    DeleteObject(p);
}

/* hora do dia muda com a distancia: amanhecer -> entardecer */
static void skyColors(int *topR, int *topG, int *topB, int *botR, int *botG, int *botB) {
    float d = (float)distance / 4000.0f; /* 0..~1.5 */
    if (d > 1) d = 1;
    /* do azul-dia ao laranja-pôr-do-sol */
    *topR = (int)(90 + 160 * d);  *topG = (int)(170 - 90 * d);  *topB = (int)(230 - 160 * d);
    *botR = (int)(180 + 60 * d);  *botG = (int)(220 - 110 * d); *botB = (int)(240 - 180 * d);
    if (*topR > 255) *topR = 255; if (*topG < 0) *topG = 0; if (*topB < 0) *topB = 0;
    if (*botR > 255) *botR = 255; if (*botG < 0) *botG = 0; if (*botB < 0) *botB = 0;
}

static void drawScene(HDC hdc, int cam) {
    int tr, tg, tb, br, bg, bb;
    skyColors(&tr, &tg, &tb, &br, &bg, &bb);
    for (int y = 0; y < SCREEN_H; y += 15) {
        float f = (float)y / SCREEN_H;
        int r = tr + (br - tr) * f, g = tg + (bg - tg) * f, b = tb + (bb - tb) * f;
        rect(hdc, 0, y, SCREEN_W, 15, RGB(r, g, b));
    }

    /* sol */
    int sunX = SCREEN_W - 140 - (int)(distance * 0.5f) % 400;
    int sunY = 90 + (int)(distance * 0.3f) % 200;
    rect(hdc, sunX, sunY, 50, 50, RGB(255, 240, 180));
    rect(hdc, sunX + 8, sunY + 8, 34, 34, RGB(255, 250, 210));

    /* colinas distantes (parallax) */
    for (int layer = 0; layer < 2; layer++) {
        float f = layer == 0 ? 0.3f : 0.55f;
        int baseY = layer == 0 ? 330 : 380;
        int amp = layer == 0 ? 60 : 45;
        COLORREF c = layer == 0 ? RGB(90, 140, 90) : RGB(60, 110, 60);
        for (int sx = 0; sx < SCREEN_W; sx += 8) {
            float wx = (float)(sx + cam) * f;
            float h = sinf(wx * 0.01f) * amp + sinf(wx * 0.025f + 2.0f) * amp * 0.4f;
            rect(hdc, sx, (int)(baseY + h), 8, SCREEN_H - (int)(baseY + h), c);
        }
    }

    /* terreno */
    int startI = (int)(cam / TERRAIN_STEP) - 2;
    if (startI < 0) startI = 0;
    int endI = startI + SCREEN_W / TERRAIN_STEP + 4;
    if (endI > TERRAIN_N) endI = TERRAIN_N;

    HPEN gp = CreatePen(PS_SOLID, 2, RGB(80, 140, 60));
    HPEN old = (HPEN)SelectObject(hdc, gp);
    for (int i = startI; i < endI; i++) {
        float x1 = (float)i * TERRAIN_STEP - cam;
        float x2 = (float)(i + 1) * TERRAIN_STEP - cam;
        float y1 = terrain[i] - 2;
        float y2 = terrain[i + 1] - 2;
        MoveToEx(hdc, (int)x1, (int)y1, NULL);
        LineTo(hdc, (int)x2, (int)y2);
    }
    SelectObject(hdc, old);
    DeleteObject(gp);

    /* preenche abaixo do terreno */
    for (int i = startI; i < endI; i++) {
        int x = (int)(i * TERRAIN_STEP - cam);
        int y = (int)terrain[i];
        int w = (int)TERRAIN_STEP + 1;
        int h = SCREEN_H - y;
        /* xadrez de terra */
        int shade = ((i / 25) % 2) ? 1 : 0;
        rect(hdc, x, y, w, 12, shade ? RGB(70, 130, 55) : RGB(80, 145, 60)); /* grama */
        rect(hdc, x, y + 12, w, h - 12, shade ? RGB(130, 90, 55) : RGB(140, 100, 60)); /* terra */
    }

    /* arvores/cactos decorativos (deterministico) */
    for (int i = startI / 20; i < endI / 20 + 1; i++) {
        unsigned h = (unsigned)(i * 2654435761u);
        if (h % 3 != 0) continue;
        float tx = (float)(i * 20 * TERRAIN_STEP) + (h % 300);
        float sx = tx - cam;
        if (sx < -60 || sx > SCREEN_W + 60) continue;
        float gy = heightAt(tx);
        int type = (h >> 8) % 3;
        if (type == 0) { /* arvore */
            rect(hdc, (int)sx - 3, (int)gy - 50, 6, 50, RGB(90, 55, 30));
            rect(hdc, (int)sx - 25, (int)gy - 90, 50, 45, RGB(30, 110, 50));
            rect(hdc, (int)sx - 15, (int)gy - 105, 30, 25, RGB(40, 135, 60));
        } else if (type == 1) { /* cacto */
            rect(hdc, (int)sx - 4, (int)gy - 45, 8, 45, RGB(50, 140, 70));
            rect(hdc, (int)sx - 16, (int)gy - 35, 12, 6, RGB(50, 140, 70));
            rect(hdc, (int)sx - 16, (int)gy - 40, 6, 14, RGB(50, 140, 70));
            rect(hdc, (int)sx + 4, (int)gy - 30, 12, 6, RGB(50, 140, 70));
        } else { /* pedra */
            rect(hdc, (int)sx - 12, (int)gy - 18, 24, 18, RGB(120, 120, 125));
            rect(hdc, (int)sx - 8, (int)gy - 24, 16, 8, RGB(135, 135, 140));
        }
    }

    /* obstáculos */
    for (int i = 0; i < nObstacles; i++) {
        Obstacle *o = &obstacles[i];
        float sx = o->x - cam;
        if (sx < -100 || sx > SCREEN_W + 100) continue;
        int x = (int)sx, y = (int)o->y;
        switch (o->type) {
            case 0: /* pedra */
                rect(hdc, x, y, (int)o->w, (int)o->h, RGB(110, 105, 100));
                rect(hdc, x + 4, y - 6, (int)o->w - 8, 10, RGB(125, 120, 115));
                break;
            case 1: /* tronco */
                rect(hdc, x, y, (int)o->w, (int)o->h, RGB(110, 70, 35));
                rect(hdc, x, y, (int)o->w, 5, RGB(140, 95, 50));
                break;
            case 2: /* cerca */
                rect(hdc, x, y, 6, (int)o->h, RGB(130, 85, 45));
                rect(hdc, x + (int)o->w - 6, y, 6, (int)o->h, RGB(130, 85, 45));
                rect(hdc, x, y + 8, (int)o->w, 6, RGB(150, 100, 55));
                rect(hdc, x, y + (int)o->h - 14, (int)o->w, 6, RGB(150, 100, 55));
                break;
            default: /* arvore caida */
                rect(hdc, x, y + (int)o->h - 14, (int)o->w, 14, RGB(100, 60, 30));
                rect(hdc, x + (int)o->w - 20, y, 20, 20, RGB(40, 120, 50));
                break;
        }
    }
}

static void drawBike(HDC hdc, int cam) {
    float bx = bike.x - cam;
    float by = bike.y;
    int cx = (int)bx;

    if (bike.crashTimer > 0) {
        /* moto tombada */
        rect(hdc, cx - 15, (int)by - 8, 50, 8, RGB(60, 60, 70));
        rect(hdc, cx + 5, (int)by - 22, 8, 16, RGB(200, 60, 50));
        rect(hdc, cx - 20, (int)by - 6, 10, 10, RGB(30, 30, 30));
        rect(hdc, cx + 30, (int)by - 6, 10, 10, RGB(30, 30, 30));
        return;
    }

    /* rodas */
    int wr = (int)bike.wheelRot % 10;
    rect(hdc, cx - 2, (int)by - 12, 14, 12, RGB(25, 25, 25));
    rect(hdc, cx + BIKE_W - 12, (int)by - 12, 14, 12, RGB(25, 25, 25));
    rect(hdc, cx + 2 + wr, (int)by - 9, 4, 6, RGB(150, 150, 150));
    rect(hdc, cx + BIKE_W - 10 + wr, (int)by - 9, 4, 6, RGB(150, 150, 150));

    /* quadro */
    rect(hdc, cx + 4, (int)by - 22, BIKE_W - 8, 8, RGB(200, 50, 40));
    rect(hdc, cx + BIKE_W - 16, (int)by - 30, 6, 14, RGB(160, 40, 35)); /* tanque */

    /* piloto (inclina com lean) */
    int px = cx + BIKE_W / 2;
    int py = (int)by - 22;
    int leanPx = (int)(bike.lean * 14);
    /* tronco */
    line(hdc, px, py, px - 6 + leanPx, py - 20, RGB(220, 140, 60), 6);
    /* bracos ate o guidom */
    line(hdc, px - 6 + leanPx, py - 20, px + 14, py - 26, RGB(220, 140, 60), 4);
    /* cabeca */
    rect(hdc, px - 10 + leanPx, py - 32, 10, 10, RGB(230, 190, 140));
    /* capacete */
    rect(hdc, px - 12 + leanPx, py - 36, 14, 6, RGB(240, 200, 40));
    /* pernas */
    line(hdc, px - 4 + leanPx, py - 14, px + 8, py - 2, RGB(40, 60, 140), 5);
}

static void drawHUD(HDC hdc) {
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));

    rect(hdc, 10, 10, 330, 26, RGB(0, 0, 0));
    char buf[96];
    sprintf(buf, "DISTANCIA: %d m", distance);
    TextOutA(hdc, 18, 14, buf, (int)strlen(buf));
    sprintf(buf, "TEMPO: %.1f s", raceTime + timePenalty);
    TextOutA(hdc, 160, 14, buf, (int)strlen(buf));
    sprintf(buf, "RECORDE: %d m", bestDist);
    TextOutA(hdc, 280, 14, buf, (int)strlen(buf));

    /* velocidade */
    rect(hdc, 10, 40, 140, 16, RGB(0, 0, 0));
    sprintf(buf, "VEL: %d", (int)(bike.speed * 8));
    TextOutA(hdc, 18, 42, buf, (int)strlen(buf));

    if (gameState == 2) {
        rect(hdc, SCREEN_W / 2 - 220, SCREEN_H / 2 - 70, 440, 140, RGB(0, 0, 0));
        SetTextColor(hdc, RGB(255, 220, 80));
        TextOutA(hdc, SCREEN_W / 2 - 130, SCREEN_H / 2 - 55, "FASE COMPLETA!", 18);
        SetTextColor(hdc, RGB(255, 255, 255));
        sprintf(buf, "Distancia: %d m   Tempo: %.1f s", distance, raceTime + timePenalty);
        TextOutA(hdc, SCREEN_W / 2 - 150, SCREEN_H / 2 - 20, buf, (int)strlen(buf));
        TextOutA(hdc, SCREEN_W / 2 - 110, SCREEN_H / 2 + 10, "ENTER p/ jogar de novo", 27);
        TextOutA(hdc, SCREEN_W / 2 - 140, SCREEN_H / 2 + 35, "ESC p/ sair", 12);
    }

    /* instrucoes iniciais */
    if (distance < 50 && raceTime < 8.0f && gameState == 0) {
        rect(hdc, SCREEN_W / 2 - 260, SCREEN_H - 80, 520, 60, RGB(0, 0, 0));
        SetTextColor(hdc, RGB(255, 255, 255));
        TextOutA(hdc, SCREEN_W / 2 - 250, SCREEN_H - 72, "SETA CIMA/W: acelerar   SETA BAIXO/S: frear", 51);
        TextOutA(hdc, SCREEN_W / 2 - 250, SCREEN_H - 52, "SETA ESQ/DIR: inclinar no ar   Salte as subidas!", 55);
    }
}

/* ---------- loop ---------- */

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, SCREEN_W, SCREEN_H);
            SelectObject(mem, bmp);

            int cam = (int)camX;
            drawScene(mem, cam);
            drawBike(mem, cam);
            drawHUD(mem);

            BitBlt(hdc, 0, 0, SCREEN_W, SCREEN_H, mem, 0, 0, SRCCOPY);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow) {
    WNDCLASSA wc = {0};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "EnduroClass";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassA(&wc);

    HWND hwnd = CreateWindowExA(0, "EnduroClass", "Enduro",
        WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, SCREEN_W + 16, SCREEN_H + 40,
        NULL, NULL, hInst, NULL);
    ShowWindow(hwnd, nShow);

    genTerrain();
    genObstacles();
    resetBike();
    bestDist = 0;
    gameState = 0;

    MSG msg;
    lastTick = GetTickCount();
    while (1) {
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return 0;
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        DWORD now = GetTickCount();
        if (now - lastTick >= 16) {
            lastTick = now;
            gameLogic();
            InvalidateRect(hwnd, NULL, FALSE);
        }
        Sleep(1);
    }
    return 0;
}
