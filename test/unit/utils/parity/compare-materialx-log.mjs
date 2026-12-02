// Differential check for the native MaterialXLog port.
//
// The pinned module has no imports at all, so it is imported straight from the checkout. The code table and the
// collected entries, including the exact filtered arrays for errors and warnings, are compared as data.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [ upstream, probe ] = process.argv.slice(2);
const lock = (await import('../../../../upstream.json', { with: { type: 'json' } })).default;
assert.equal(execFileSync('git', [ '-C', upstream, 'rev-parse', 'HEAD' ], { encoding: 'utf8' }).trim(), lock.commit);

const { MaterialXLogCodes, MaterialXLog } = await import(
  pathToFileURL(path.join(upstream, 'examples/jsm/loaders/materialx/MaterialXLog.js')).href
);

const log = new MaterialXLog();
const emptyErrors = log.errors.length;
const emptyWarnings = log.warnings.length;

log.add(MaterialXLogCodes.UNSUPPORTED_NODE, 'node is unsupported');
log.add(MaterialXLogCodes.IGNORED_SURFACE_INPUT, 'surface input ignored', 'surfaceShader');
log.add(MaterialXLogCodes.TYPE_MISMATCH, 'type mismatch');
log.add(MaterialXLogCodes.MISSING_REFERENCE, 'reference missing');
log.add(MaterialXLogCodes.TEXTURE_LOAD_FAILED, 'texture failed', 'imageNode');

const entryToValue = (entry) => {
  const value = {
    code: entry.code,
    severity: entry.severity,
    message: entry.message,
    hasNodeName: entry.nodeName !== undefined && entry.nodeName !== null
  };
  if (value.hasNodeName) value.nodeName = entry.nodeName;
  return value;
};

const expected = {
  emptyErrors,
  emptyWarnings,
  codes: Object.fromEntries(
    Object.entries(MaterialXLogCodes).map(([ name, code ]) => [ name, { label: code.label, severity: code.severity } ])
  ),
  entryCount: log.entries.length,
  entries: log.entries.map(entryToValue),
  errors: log.errors.map(entryToValue),
  warnings: log.warnings.map(entryToValue)
};

function nativeBehavior() {
  const out = {};
  const ctor = MaterialXLog, codes = MaterialXLogCodes, proto = ctor.prototype, log = new ctor();
  const {entries, add} = log;
  const {errors, warnings, add: method} = Object.getOwnPropertyDescriptors(proto);
  out.source = [ctor, errors.get, warnings.get, add].map(fn => Function.prototype.toString.call(fn).replaceAll('\r\n', '\n'));
  out.shape = [ctor.name, ctor.length, Object.keys(proto), Object.keys(log), errors.get.name,
    errors.enumerable, errors.configurable, warnings.get.name, add.length, method.writable, method.enumerable, method.configurable];
  const code = codes.INVALID_VALUE;
  out.codes = structuredClone(codes);
  out.codeKeys = Object.keys(codes);
  out.identity = [ctor === MaterialXLog, codes === MaterialXLogCodes, MaterialXLogCodes.INVALID_VALUE === code,
    new ctor().entries !== entries];
  const payload = {test: true};
  const initial = add.call(log, code, payload, payload);
  code.label = 'changed';
  code.severity = 'warning';
  add.call(log, code, null, '');
  add.call(log, code, false, 0);
  add.call(log, code, 0, false);
  add.call(log, code, 'omitNull', null);
  add.call(log, {});
  const first = entries[0], filtered = log.errors;
  out.values = [initial === undefined, Object.keys(first), Object.keys(entries[5]),
    first.message === payload, first.nodeName === payload, filtered[0] === first, filtered !== log.errors,
    Object.hasOwn(entries[4], 'nodeName'), Object.hasOwn(entries[5], 'message'), entries[5].message === undefined,
    filtered.length, log.warnings.length];
  first.severity = 'warning';
  out.refilter = [log.errors.length, log.warnings.length, filtered.length];
  out.entries = entries;

  const trace = [];
  const replacement = {
    push(entry) { trace.push(['push', this === replacement, entry.code]); return true; },
    filter(check) { trace.push(['filter', this === replacement, check.length, check.toString(), check({severity:'warning'})]); return replacement; },
  };
  log.entries = replacement;
  const replacementCode = {
    get label() { trace.push('label'); return 'label'; },
    get severity() { trace.push('severity'); return 'severity'; },
  };
  codes.INVALID_VALUE = replacementCode;
  out.replaced = MaterialXLogCodes.INVALID_VALUE === replacementCode;
  const pushed = add.call(log, replacementCode, 'custom');
  out.dynamic = [pushed === undefined, log.errors === replacement, log.warnings === replacement, trace];
  const throwsTypeError = fn => { try { fn(); return false; } catch (e) { return e instanceof TypeError; } };
  out.throws = [throwsTypeError(() => add.call(log, null)), throwsTypeError(() => ctor())];
  return JSON.parse(JSON.stringify(out));
}
expected.native = nativeBehavior();
const actual = JSON.parse(execFileSync(path.resolve(probe), { encoding: 'utf8' }));
assert.deepEqual(actual, expected);
console.log('MaterialXLog parity passed');
