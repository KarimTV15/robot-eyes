// Copies the built 1.85C robot firmware into the web app (webapp/public/flash)
// so the update page can install it from the browser (ESP Web Tools).
//
//   pio run -e robot_eyes_185c            (build first)
//   node tools/publish_firmware.mjs       (then commit webapp/public/flash)
//
// The four parts go to the same addresses as 'pio run -t upload'. NVS (pairings,
// drink interval) and the LittleFS partition (task list) are not touched.
import { createHash } from 'node:crypto';
import { copyFileSync, existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const env = process.argv[2] ?? 'robot_eyes_185c';
const build = join(root, '.pio', 'build', env);
const pioHome = process.env.PLATFORMIO_CORE_DIR ?? join(homedir(), '.platformio');
const bootApp0 = join(pioHome, 'packages', 'framework-arduinoespressif32', 'tools', 'partitions', 'boot_app0.bin');
const out = join(root, 'webapp', 'public', 'flash', 'firmware');

const parts = [
  { src: join(build, 'bootloader.bin'), name: 'bootloader.bin', offset: 0x0 },
  { src: join(build, 'partitions.bin'), name: 'partitions.bin', offset: 0x8000 },
  { src: bootApp0, name: 'boot_app0.bin', offset: 0xe000 },
  { src: join(build, 'firmware.bin'), name: 'firmware.bin', offset: 0x10000 },
];
for (const p of parts) {
  if (!existsSync(p.src)) {
    console.error(`missing ${p.src} - build first: pio run -e ${env}`);
    process.exit(1);
  }
}

const header = readFileSync(join(root, 'include', 'app_config.h'), 'utf8');
const version = /#define ROBOT_EYES_VERSION "([^"]+)"/.exec(header)?.[1];
if (!version) {
  console.error('ROBOT_EYES_VERSION not found in include/app_config.h');
  process.exit(1);
}
const app = readFileSync(join(build, 'firmware.bin'));
if (!app.includes(Buffer.from(version))) {
  console.error(`firmware.bin does not contain version ${version} - rebuild ${env}`);
  process.exit(1);
}

mkdirSync(out, { recursive: true });
const sums = [];
for (const p of parts) {
  copyFileSync(p.src, join(out, p.name));
  const sha = createHash('sha256').update(readFileSync(p.src)).digest('hex');
  sums.push(`${sha}  ${p.name}`);
}
writeFileSync(join(out, 'SHA256SUMS.txt'), sums.join('\n') + '\n');

const today = new Date();
const built = `${String(today.getDate()).padStart(2, '0')}.${String(today.getMonth() + 1).padStart(2, '0')}.${today.getFullYear()}`;
const manifest = {
  name: 'Robot Eyes',
  version,
  built,
  board: 'Waveshare ESP32-S3 1.85C',
  // Never erase: keeps pairings, settings and the task list.
  new_install_prompt_erase: false,
  new_install_improv_wait_time: 0,
  builds: [
    {
      chipFamily: 'ESP32-S3',
      parts: parts.map((p) => ({ path: `firmware/${p.name}`, offset: p.offset })),
    },
  ],
};
writeFileSync(join(root, 'webapp', 'public', 'flash', 'manifest.json'), JSON.stringify(manifest, null, 2) + '\n');
console.log(`published ${env} ${version} (${app.length} bytes) to webapp/public/flash`);
