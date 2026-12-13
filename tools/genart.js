const fs = require('fs');
const { PNG } = require('pngjs');

const SRC = '../vibe_images/drumchain-title-concept_1797147722721_2dc9523b.png';
const W = 240, H = 135;
const png = PNG.sync.read(fs.readFileSync(SRC));
const SW = png.width, SH = png.height;

function srcPx(x, y) {
  const i = (y * SW + x) * 4;
  return [png.data[i], png.data[i + 1], png.data[i + 2]];
}
// box downsample
const img = new Array(W * H);
for (let dy = 0; dy < H; dy++) {
  for (let dx = 0; dx < W; dx++) {
    const x0 = Math.floor(dx * SW / W), x1 = Math.floor((dx + 1) * SW / W);
    const y0 = Math.floor(dy * SH / H), y1 = Math.floor((dy + 1) * SH / H);
    let r = 0, g = 0, b = 0, n = 0;
    for (let y = y0; y < y1; y++) for (let x = x0; x < x1; x++) {
      const p = srcPx(x, y); r += p[0]; g += p[1]; b += p[2]; n++;
    }
    img[dy * W + dx] = [Math.round(r / n), Math.round(g / n), Math.round(b / n)];
  }
}
// 背景深蓝 -> 暗橙纵向渐变(与橙边框/肉色鼓面和谐); 阴影保留更深的暗橙
const orig = img.slice();
const gtop = [94, 44, 14], gbot = [46, 20, 8];
const grad = [];
for (let y = 0; y < H; y++) {
  const t = y / (H - 1);
  grad.push([0, 1, 2].map(i => Math.round(gtop[i] + (gbot[i] - gtop[i]) * t)));
}
for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
  const p = orig[y * W + x];
  const sum = p[0] + p[1] + p[2];
  if (sum < 120 && p[2] > p[0] + 20 && p[2] > p[1] + 20) {
    const inShadow = x >= 96 && x < 144 && y >= 119 && y < 128;
    img[y * W + x] = (inShadow && sum < 60) ? [14, 8, 5] : grad[y];
  }
}
// x=6 会采到左上角青角标/左边缘菱形; x=66 整列都是干净背景
const rowBg = [];
for (let dy = 0; dy < H; dy++) rowBg.push(img[dy * W + 66]);

// 吉祥物 = 暖色或亮白像素(用原图判定, 避免新背景条纹干扰); 背景深蓝/阴影/扫描线一律不算
const warm = p => (p[0] > p[2] + 10) || (p[0] > 150 && p[1] > 150 && p[2] > 150);
const RX0 = 74, RX1 = 156, RY0 = 44, RY1 = 110;
const inLogo = (x, y) => y < 50 && x >= 100 && x < 140; // 橙色カ＃ logo 不属于吉祥物
const mask = new Array(W * H).fill(false);
let minX = 999, minY = 999, maxX = -1, maxY = -1;
for (let y = RY0; y < RY1; y++) for (let x = RX0; x < RX1; x++) {
  if (inLogo(x, y)) continue;
  if (warm(orig[y * W + x])) {
    mask[y * W + x] = true;
    if (x < minX) minX = x; if (x > maxX) maxX = x;
    if (y < minY) minY = y; if (y > maxY) maxY = y;
  }
}
console.log('mascot bbox', minX, minY, maxX, maxY, 'size', maxX - minX + 1, maxY - minY + 1);

const bg = img.slice();
for (let y = minY; y <= maxY; y++) for (let x = minX; x <= maxX; x++) bg[y * W + x] = rowBg[y];
const erase = (x0, y0, x1, y1) => { for (let y = y0; y < y1; y++) for (let x = x0; x < x1; x++) bg[y * W + x] = rowBg[y]; };
erase(100, 4, 138, 50);   // 顶部カ＃占位 -> 留给中文标题
erase(108, 114, 130, 121); // 底部占位小字符 -> 留给闪烁提示
erase(98, 122, 142, 126);  // 底部空白占位条 -> 提示文字写在保留的阴影上
// 右下角"AI 生成"水印: 用左下角镜像像素覆盖(边框左右对称)
for (let y = 126; y < H; y++) for (let x = 200; x < W; x++) bg[y * W + x] = img[y * W + (W - 1 - x)];

const MW = maxX - minX + 1, MH = maxY - minY + 1;
const masc = new Array(MW * MH);
for (let y = 0; y < MH; y++) for (let x = 0; x < MW; x++) {
  const gi = (minY + y) * W + (minX + x);
  masc[y * MW + x] = mask[gi] ? img[gi] : null;
}
// nearest downscale for gameplay
const GW = 44, GH = 40;
const game = new Array(GW * GH);
for (let y = 0; y < GH; y++) for (let x = 0; x < GW; x++) {
  const sx = Math.floor(x * MW / GW), sy = Math.floor(y * MH / GH);
  game[y * GW + x] = masc[sy * MW + sx];
}
// pushImage 按屏幕字节序(swap565)直拷 uint16 源, 故输出需高低字节交换
const rgb565 = p => {
  if (p === null) return 0xFFFF;
  const v = ((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3);
  return ((v << 8) | (v >> 8)) & 0xFFFF;
};
const arr = a => a.map(p => '0x' + rgb565(p).toString(16).padStart(4, '0')).join(',');

let out = '// 由概念图降采样生成, 勿手改\n#pragma once\n#include <pgmspace.h>\n';
out += `static const uint16_t TITLE_BG[${W * H}] PROGMEM = {${arr(bg)}};\n`;
out += `static const uint16_t TITLE_MASCOT[${MW * MH}] PROGMEM = {${arr(masc)}};\n`;
out += `static const uint16_t GAME_MASCOT[${GW * GH}] PROGMEM = {${arr(game)}};\n`;
out += `static const int TM_X = ${minX}, TM_Y = ${minY}, TM_W = ${MW}, TM_H = ${MH};\n`;
out += `static const int GM_W = ${GW}, GM_H = ${GH};\n`;
fs.writeFileSync('../DrumChain/art.h', out);
console.log('art.h bytes', out.length);

// preview: bg + mascot 合成, 供目检
const pv = new PNG({ width: W, height: H });
const put = (x, y, p) => {
  const i = (y * W + x) * 4;
  pv.data[i] = p[0]; pv.data[i + 1] = p[1]; pv.data[i + 2] = p[2]; pv.data[i + 3] = 255;
};
for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) put(x, y, bg[y * W + x]);
for (let y = 0; y < MH; y++) for (let x = 0; x < MW; x++) {
  const p = masc[y * MW + x];
  if (p) put(minX + x, minY + y, p);
}
fs.writeFileSync('preview.png', PNG.sync.write(pv));
console.log('preview.png written');