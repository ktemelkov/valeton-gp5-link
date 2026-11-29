'use strict';

const CURRENT_PRESET_QUERY = [0x80, 0x80, 0xf0, 0x00, 0x07, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x01, 0x02, 0x04, 0x03, 0xf7];

function decodePresetPacket(bytes, start, size, type) {
  if (bytes.length !== start + 4 + size * 2 || bytes[start] !== 0xf0 || bytes[bytes.length - 1] !== 0xf7) return null;
  for (let i = start + 1; i < bytes.length - 1; i++) if (bytes[i] > 15) return null;
  const raw = Array.from({ length: size }, (_, i) => bytes[start + 3 + i * 2] * 16 + bytes[start + 4 + i * 2]);
  let crc = 0;
  for (const byte of raw) {
    crc ^= byte;
    for (let bit = 0; bit < 8; bit++) crc = ((crc << 1) ^ ((crc & 0x80) ? 0x07 : 0)) & 0xff;
  }
  if (crc !== bytes[start + 1] * 16 + bytes[start + 2] ||
      raw[0] !== 1 || raw[1] !== 0 || raw[2] !== size - 3 || raw[3] !== type ||
      raw[4] !== 0x43 || raw[5] >= 100 || raw[6] !== 0 ||
      (size === 9 && (raw[7] !== 0 || raw[8] !== 0))) return null;
  return raw[5];
}

function parsePresetMessage(bytes) {
  if (bytes[0] === 0x80 && bytes[1] === 0x80 && bytes[2] === 0x80 && bytes[3] === 0x80) {
    return decodePresetPacket(bytes, 4, 9, 0x11) === null ? null : { echo: true };
  }
  const start = bytes[0] === 0xf0 ? 0 :
    (bytes[0] === 0x80 && bytes[1] === 0x80 && bytes[2] === 0xf0 ? 2 : -1);
  if (start < 0) return null;
  const index = decodePresetPacket(bytes, start, 7, 0x12) ?? decodePresetPacket(bytes, start, 9, 0x12);
  return index === null ? null : { index };
}

function parsePedalDiagnostic(view) {
  const text = new TextDecoder().decode(view);
  const lines = text.split('\n');
  if (text.length > 320 || !text.endsWith('\n') || !lines[0].startsWith('phase=') ||
      lines[0].length === 6 || lines.slice(0, -1).some(line => !line) ||
      !lines.some(line => line.startsWith('failure_phase=') && line.length > 14))
    throw new Error('Invalid pedal diagnostics');
  const state = /^linked=([01]) ready=([01])(?: |$)/.exec(lines[1] || '');
  const details = /^security=(\d+) key_size=(\d+) mtu=(\d+)$/.exec(lines[2] || '');
  if (!state || !details || Number(state[2]) > Number(state[1]) ||
      Number(details[1]) > 4 || Number(details[2]) > 16 || Number(details[3]) > 517 ||
      (state[1] === '0' && Number(details[3]) !== 0)) throw new Error('Invalid pedal diagnostics');
  return { linked: state[1] === '1', ready: state[2] === '1', mtu: Number(details[3]) };
}

class PresetMonitor {
  constructor({ readDiagnostic, sendQuery, canOperate, onStatus, onPreset, onUnavailable }) {
    Object.assign(this, { readDiagnostic, sendQuery, canOperate, onStatus, onPreset, onUnavailable });
    this.generation = 0;
    this.idleWaiters = [];
  }

  whenIdle() {
    if (!this.reading && !this.writing) return Promise.resolve();
    return new Promise(resolve => this.idleWaiters.push(resolve));
  }

  finishIO() {
    if (!this.reading && !this.writing) this.idleWaiters.splice(0).forEach(resolve => resolve());
  }

  start() {
    this.stop();
    this.running = true;
    this.onStatus('Checking GP-5 connection...');
    this.poll(this.generation);
  }

  stop() {
    this.generation++;
    this.running = false;
    clearTimeout(this.pollTimer);
    clearTimeout(this.queryTimer);
    this.ready = false;
    this.index = null;
    this.queryPhase = null;
  }

  async poll(generation) {
    if (!this.running || generation !== this.generation) return;
    if (this.canOperate() && !this.writing) {
      try {
        this.reading = true;
        const first = parsePedalDiagnostic(await this.readDiagnostic());
        const second = parsePedalDiagnostic(await this.readDiagnostic());
        if (!this.running || generation !== this.generation) return;
        if (first.linked !== second.linked || first.ready !== second.ready || first.mtu !== second.mtu)
          throw new Error('Pedal diagnostics changed during read');
        if (!second.ready) {
          this.ready = false;
          this.index = null;
          clearTimeout(this.queryTimer);
          this.queryPhase = null;
          this.onUnavailable();
          this.onStatus('GP-5 not ready.');
        } else if (!this.ready) {
          this.ready = true;
          this.onStatus('Reading current preset...');
          this.scheduleQuery(0);
        }
      } catch (error) {
        if (!this.running || generation !== this.generation) return;
        this.ready = false;
        this.index = null;
        clearTimeout(this.queryTimer);
        this.queryPhase = null;
        this.onUnavailable();
        this.onStatus(`Preset monitoring unavailable: ${error.message}`);
      } finally {
        this.reading = false;
        this.finishIO();
      }
    }
    if (this.running && generation === this.generation)
      this.pollTimer = setTimeout(() => this.poll(generation), 2000);
  }

  scheduleQuery(delay) {
    clearTimeout(this.queryTimer);
    this.queryPhase = 'delay';
    this.attempts = 0;
    const generation = this.generation;
    this.queryTimer = setTimeout(() => this.query(generation), delay);
  }

  async query(generation) {
    if (!this.running || !this.ready || generation !== this.generation) return;
    if (!this.canOperate() || this.reading || this.writing) {
      this.queryTimer = setTimeout(() => this.query(generation), 200);
      return;
    }
    if (this.attempts >= 3) {
      this.queryPhase = null;
      this.onStatus('Current preset unavailable: GP-5 did not respond.');
      return;
    }
    this.attempts++;
    this.queryPhase = 'waiting';
    this.queryTimer = setTimeout(() => this.query(generation), 500);
    try {
      this.writing = true;
      await this.sendQuery(CURRENT_PRESET_QUERY);
    } catch (error) {
      if (this.running && generation === this.generation && this.queryPhase === 'waiting')
        this.onStatus(`Current preset query failed: ${error.message}`);
    } finally {
      this.writing = false;
      this.finishIO();
    }
  }

  receive(bytes) {
    if (!this.running || !this.ready) return;
    const message = parsePresetMessage(bytes);
    if (!message) return;
    if (message.echo) {
      this.onStatus('Confirming current preset...');
      this.scheduleQuery(250);
      return;
    }
    if (this.queryPhase === 'waiting') {
      clearTimeout(this.queryTimer);
      this.queryPhase = null;
    }
    const changed = this.index !== null && this.index !== message.index;
    this.index = message.index;
    this.onPreset(message.index, changed);
  }
}

if (typeof module !== 'undefined') module.exports = { parsePresetMessage, parsePedalDiagnostic, PresetMonitor, CURRENT_PRESET_QUERY };
