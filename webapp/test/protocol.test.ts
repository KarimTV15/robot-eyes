// @vitest-environment node
// One protocol definition: protocol/protocol.json -> C++ header + TS module.
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { describe, expect, it } from 'vitest';
import { FRAMING, LIMITS, UUIDS } from '../src/protocol/generated';

const root = resolve(__dirname, '../..');

describe('shared protocol definition', () => {
  it('generated files are up to date with protocol/protocol.json', () => {
    const out = execFileSync(process.execPath, [resolve(root, 'tools/gen_protocol.mjs'), '--check'], { encoding: 'utf8' });
    expect(out).toMatch(/up to date/);
  });

  it('the TS module, the C++ header and BLE_PROTOCOL.md carry the same UUIDs', () => {
    const header = readFileSync(resolve(root, 'include/protocol_generated.h'), 'utf8');
    const doc = readFileSync(resolve(root, 'BLE_PROTOCOL.md'), 'utf8').toLowerCase();
    for (const uuid of Object.values(UUIDS)) {
      expect(header.toLowerCase()).toContain(uuid.toLowerCase());
      expect(doc).toContain(uuid.toLowerCase());
    }
    expect(header).toContain(`kMaxTasks = ${LIMITS.maxTasks}`);
    expect(header).toContain(`kMaxFrameSize = ${FRAMING.maxFrameSize}`);
  });
});
