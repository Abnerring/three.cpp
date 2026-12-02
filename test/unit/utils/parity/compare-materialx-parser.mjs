import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe, browserFlag, browser] = process.argv.slice(2);
if (!upstream || !probe || (browserFlag && (browserFlag !== '--browser' || !browser)))
    throw new Error('Usage: node compare-materialx-parser.mjs <three.js> <probe> [--browser <Chromium executable>]');
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), lock.commit);
const parser = await import(pathToFileURL(path.resolve(upstream, 'examples/jsm/loaders/materialx/parse/MaterialXParser.js')));

// Shared callbacks let native, upstream tree traversal, and browser XML parsing produce the same trace.
function evaluate(input, parse) {
    const events = [];
    function create(xml, path) {
        const name = xml.nodeName;
        const details = [];
        if ('text' in input) {
            for (const key of ['name', 'value', 'missing', 'mx:filename', 'xmlns', 'xmlns:mx', 'constructor', '__proto__'])
                details.push(xml.getAttribute(key));
            details.push(xml.localName, xml.prefix, xml.namespaceURI, xml.textContent, xml.parentElement?.nodeName ?? null);
        }
        events.push(['create', name, path, details]);
        if (name === input.failCreate) throw new Error('create');
        return {
            name, children: [], nodePath: name === 'skip' ? '' : String(path) + '/' + name,
            add(child) {
                events.push(['attach', this.name, child.name]);
                if (child.name === input.failAttach) throw new Error('attach');
                this.children.push(child);
            },
        };
    }
    function register(node) {
        events.push(['register', node.nodePath]);
        if (node.name === input.failRegister) throw new Error('register');
    }
    try {
        return { events, root: parse(create, register) };
    } catch (error) {
        return { events, error: error.message };
    }
}

function element(nodeName, attributes = {}, content = [], namespaceURI = null) {
    const [prefix, localName] = nodeName.includes(':') ? nodeName.split(':') : [null, nodeName];
    const children = content.filter(value => typeof value !== 'string');
    const node = {
        nodeName, prefix, localName, namespaceURI, children, parentElement: null,
        getAttribute(key) { return Object.hasOwn(attributes, key) ? attributes[key] : null; },
        textContent: content.map(value => typeof value === 'string' ? value : value.textContent).join(''),
    };
    for (const child of children) child.parentElement = node;
    return node;
}

// Pair valid XML with independently specified elements so that the native XML backend is exercised in every run.
const material = 'urn:example:materialx', resources = 'urn:example:assets';
const fixtures = [
    ['<materialx/>', element('materialx')],
    ['<?xml version="1.0" encoding="UTF-8"?><!--before--><materialx>前🙂' +
        '<input name="蓝色" value="&amp;&quot;&apos;&lt;&gt;&#x1F642;"/>中<![CDATA[<after>&]]>' +
        '<?step ignore?><empty></empty><!--hidden-->后</materialx>',
        element('materialx', {}, ['前🙂', element('input', { name: '蓝色', value: '&"\'<>🙂' }), '中<after>&', element('empty'), '后'])],
    ['<materialx xmlns="' + material + '" xmlns:mx="' + resources + '">' +
        '<mx:image mx:filename="图像.exr" name="" constructor="ctor" __proto__="data">a' +
        '<input xmlns="">b&amp;c</input>d</mx:image><leaf/></materialx>',
        element('materialx', { xmlns: material, 'xmlns:mx': resources }, [
            element('mx:image', { 'mx:filename': '图像.exr', name: '', constructor: 'ctor', ['__proto__']: 'data' },
                ['a', element('input', { xmlns: '' }, ['b&c']), 'd'], resources),
            element('leaf', {}, [], material),
        ], material)],
    ['<x name="a\tb\nc" value="a&#x9;b&#10;c">a\r\nb\rc&#13;d</x>',
        element('x', { name: 'a b c', value: 'a\tb\nc' }, ['a\nb\nc\rd'])],
    ['<!DOCTYPE materialx [<!ENTITY label "浅色">]><materialx name="&label;">&label; &amp; dark</materialx>',
        element('materialx', { name: '浅色' }, ['浅色 & dark'])],
    ['<root><skip><deep/><other/></skip><last/></root>',
        element('root', {}, [element('skip', {}, [element('deep'), element('other')]), element('last')])],
];
const tree = (nodeName, ...children) => ({ nodeName, children });
const branching = tree('root', tree('skip', tree('deep'), tree('other')), tree('last'));
const failures = [{}, { failCreate: 'root' }, { failCreate: 'deep' }, { failRegister: 'deep' },
    { failAttach: 'deep' }, { failAttach: 'skip' }, { failRegister: 'last' }];
const treeCases = [tree('one'), branching].flatMap(tree => [undefined, null, '', '/nodegraph', 0].map(path => ({ tree, path })));
for (const fail of failures.slice(1)) treeCases.push({ tree: branching, ...fail });
const xmlCases = fixtures.flatMap(([text, root], index) =>
    (index === fixtures.length - 1 ? failures : [{}]).map(fail => ({ request: { text, ...fail }, root })));
const requests = [...treeCases, ...xmlCases.map(test => test.request)];
function nativeTraces(inputs) {
    return execFileSync(path.resolve(probe), [], {
        encoding: 'utf8', input: inputs.map(request => JSON.stringify(request)).join('\n') + '\n',
    }).trim().split('\n').map(line => JSON.parse(line));
}
const native = nativeTraces(requests);
assert.equal(native.length, requests.length);
const serializable = value => JSON.parse(JSON.stringify(value));
for (const [index, input] of treeCases.entries()) {
    const expected = evaluate(input, (create, add) => parser.parseMaterialXNodeTree(input.tree, create, add, input.path));
    assert.deepEqual(native[index], serializable(expected), JSON.stringify(input));
}
const nativeXML = native.slice(treeCases.length);
for (const [index, { request, root }] of xmlCases.entries()) {
    const expected = evaluate(request, (create, add) => parser.parseMaterialXNodeTree(root, create, add));
    assert.deepEqual(nativeXML[index], serializable(expected), JSON.stringify(request));
}
console.log(`MaterialX parser matched three.js for ${treeCases.length} tree traversals and ${xmlCases.length} XML cases.`);

if (browser) {
    const files = ['displacement.mtlx', 'open_pbr_surface_honey.mtlx'];
    const examples = files.map(file => ({ text: readFileSync(path.resolve(upstream, 'examples/materialx', file), 'utf8') }));
    const browserRequests = [...xmlCases.map(test => test.request), ...examples];
    const nativeBrowserTraces = [...nativeXML, ...nativeTraces(examples)];
    const directory = mkdtempSync(path.join(tmpdir(), 'threecpp-materialx-xml-'));
    try {
        // Both upstream functions are self-contained. Embed their original bodies so a file URL needs no module server.
        const data = Buffer.from(JSON.stringify(browserRequests)).toString('base64');
        const html = `<!doctype html><meta charset="utf-8"><pre id="results"></pre><script>
            ${parser.parseMaterialXNodeTree}
            ${parser.parseMaterialXText}
            ${evaluate}
            const inputs = JSON.parse(new TextDecoder().decode(Uint8Array.from(atob('${data}'), c => c.charCodeAt(0))));
            const outputs = inputs.map(input => evaluate(input, (create, add) => parseMaterialXText(input.text, create, add)));
            const bytes = new TextEncoder().encode(JSON.stringify(outputs));
            document.getElementById('results').textContent = btoa(Array.from(bytes, b => String.fromCharCode(b)).join(''));
            </script>`;
        const page = path.join(directory, 'oracle.html');
        writeFileSync(page, html);
        const dump = execFileSync(browser, ['--headless', '--disable-gpu', '--disable-background-networking',
            '--disable-extensions', '--no-first-run', '--no-default-browser-check', '--disable-breakpad',
            '--user-data-dir=' + path.join(directory, 'profile'), '--dump-dom', pathToFileURL(page).href], {
            encoding: 'utf8', timeout: 45_000, windowsHide: true, stdio: ['ignore', 'pipe', 'pipe'],
            env: { ...process.env, TEMP: directory, TMP: directory, TMPDIR: directory },
        });
        const encoded = dump.match(/<pre id="results">([A-Za-z0-9+/=]+)<\/pre>/)?.[1];
        assert.ok(encoded, 'Chromium did not produce a DOMParser trace');
        const oracle = JSON.parse(Buffer.from(encoded, 'base64').toString('utf8'));
        assert.equal(oracle.length, browserRequests.length);
        for (const [index, output] of oracle.entries())
            assert.deepEqual(nativeBrowserTraces[index], output, files[index - xmlCases.length] ?? JSON.stringify(browserRequests[index]));
        console.log(`Chromium DOMParser matched all ${oracle.length} native MaterialX XML traces, including ${files.join(' and ')}.`);
    } finally {
        rmSync(directory, { recursive: true, force: true, maxRetries: 5, retryDelay: 100 });
    }
}
