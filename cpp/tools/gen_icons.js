// 把 assets/icons/*.svg 原样打成 C++ 数据表，运行期交给 nanosvg 解析。
//
// 用法：node cpp/tools/gen_icons.js
// 输出：cpp/src/ui/icon_svg_data.cpp（自动生成，勿手改）
//
// 图标清单与显示顺序由 ICON_NAMES 决定，文件名为 name 的小写连字符形式，
// 加粗变体为同名加 `-bold` 后缀。

const fs = require('fs');
const path = require('path');

const root = path.resolve(__dirname, '..', '..');
const iconDir = path.join(root, 'assets', 'icons');
const outFile = path.join(root, 'cpp', 'src', 'ui', 'icon_svg_data.cpp');

const ICON_NAMES = [
  'HOME', 'CURSOR', 'CONTROL_BUTTON', 'CHEVRON_DOWN', 'TOGGLE', 'INFO', 'WEATHER_SUNNY',
  'WEATHER_MOON', 'DISMISS', 'TEXT_FONT', 'GRID', 'COPY', 'ADD', 'SUBTRACT', 'CHECKMARK',
  'ARROW_LEFT', 'ARROW_RIGHT', 'ARROW_UP', 'ARROW_DOWN', 'ARROW_TRENDING', 'CHEVRON_LEFT',
  'CHEVRON_RIGHT', 'CHEVRON_UP', 'SEARCH', 'SETTINGS', 'PERSON', 'PEOPLE', 'MAIL', 'CALENDAR_LTR',
  'CLOCK', 'CAMERA', 'IMAGE', 'DOCUMENT', 'FOLDER', 'FOLDER_OPEN', 'SAVE', 'DELETE', 'EDIT',
  'SHARE', 'LINK', 'ATTACH', 'SEND', 'ARROW_DOWNLOAD', 'ARROW_UPLOAD', 'CLOUD', 'STAR', 'HEART',
  'BOOKMARK', 'FILTER', 'ARROW_SORT', 'MORE_HORIZONTAL', 'MORE_VERTICAL', 'NAVIGATION', 'LIST',
  'TABLE', 'PIN', 'ALERT', 'QUESTION_CIRCLE', 'WARNING', 'ERROR_CIRCLE', 'CHECKMARK_CIRCLE',
  'DISMISS_CIRCLE', 'ADD_CIRCLE', 'PLAY', 'PAUSE', 'STOP', 'SPEAKER_2', 'VIDEO', 'CALL', 'CHAT',
  'COMMENT', 'THUMB_LIKE', 'THUMB_DISLIKE', 'GLOBE', 'LOCATION', 'MAP', 'ROCKET', 'LIGHTBULB',
  'PAINT_BRUSH', 'PEN', 'ERASER', 'CUT', 'CLIPBOARD', 'CODE', 'BUG', 'WRENCH', 'KEYBOARD', 'LAPTOP',
  'PHONE', 'TABLET', 'PLUG_CONNECTED', 'BATTERY_10', 'WIFI_1', 'BLUETOOTH', 'LOCK_CLOSED',
  'LOCK_OPEN', 'KEY', 'SHIELD', 'EYE', 'EYE_OFF', 'WEATHER_CLOUDY', 'UMBRELLA', 'SPARKLE', 'GIFT',
  'CART', 'WALLET', 'BUILDING', 'BRIEFCASE', 'BACKPACK', 'HAT_GRADUATION', 'FOOD', 'DRINK_COFFEE',
  'LEAF_ONE', 'BOOK_OPEN', 'NOTEBOOK', 'READING_LIST', 'SQUARE', 'SQUARE_MULTIPLE',
  'TEXT_BULLET_LIST', 'TEXT_BOLD', 'TEXT_ITALIC', 'TEXT_UNDERLINE', 'TEXT_ALIGN_LEFT',
  'TEXT_ALIGN_CENTER', 'LOCAL_LANGUAGE', 'TRANSLATE',
];

function file_of(name) {
  return name.toLowerCase().replace(/_/g, '-');
}

function read_svg(file) {
  const full = path.join(iconDir, file + '.svg');
  if (!fs.existsSync(full)) {
    throw new Error('缺少图标文件：' + file + '.svg');
  }
  const text = fs.readFileSync(full, 'utf8').replace(/\r\n/g, '\n').trim();
  if (text.includes(')SVG"')) {
    throw new Error('SVG 内容与原始字符串定界符冲突：' + file + '.svg');
  }
  return text;
}

const entries = ICON_NAMES.map((name) => {
  const file = file_of(name);
  return { name, svg: read_svg(file) };
});

const lines = [];
lines.push('// 由 cpp/tools/gen_icons.js 从 assets/icons/*.svg 生成，请勿手改。');
lines.push('// 每个图标保留原始 SVG 源码，运行期由 lunasvg 解析后栅格化缓存。');
lines.push('');
lines.push('#include "ui/icons.h"');
lines.push('');
lines.push('namespace aether {');
lines.push('namespace icons {');
lines.push('');
lines.push('const IconSource kIconSources[] = {');
for (const entry of entries) {
  lines.push('    {"icons::' + entry.name + '",');
  lines.push('     R"SVG(' + entry.svg + ')SVG"},');
}
lines.push('};');
lines.push('');
lines.push('const int kIconSourceCount =');
lines.push('    static_cast<int>(sizeof(kIconSources) / sizeof(kIconSources[0]));');
lines.push('');
lines.push('}  // namespace icons');
lines.push('}  // namespace aether');

fs.writeFileSync(outFile, lines.join('\n') + '\n');
console.log('生成 ' + outFile + '：' + entries.length + ' 个图标');
