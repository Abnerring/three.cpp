import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [ checkout, probe ] = process.argv.slice( 2 );
assert( checkout && probe, 'Usage: compare-materialx-hextile.mjs upstream-checkout executable|--oracle-only' );
const lock = JSON.parse( readFileSync( new URL( '../../../../upstream.json', import.meta.url ) ) );
const upstream = path.resolve( checkout );
const addon = 'examples/jsm/loaders/materialx/MaterialXHextile.js';
const git = ( ...args ) => execFileSync( 'git', [ '-C', upstream, ...args ], { encoding: 'utf8' } ).trim();
assert.equal( git( 'rev-parse', 'HEAD' ), lock.commit );
assert.equal( git( 'status', '--porcelain', '--', addon, 'build', 'package.json' ), '' );
const load = relative => import( pathToFileURL( path.join( upstream, relative ) ) );
const TSL = await load( 'build/three.tsl.js' );
const hextile = await load( addon );
assert.deepEqual( Object.keys( hextile ), [ 'mxHextileComputeBlendWeights', 'mxHextileCoord' ] );

const varied = { rotation: 0.67, rotationRange: [ -53, 17 ], scale: 0.81, scaleRange: [ 0.19, 1.51 ],
    offset: 0.42, offsetRange: [ -0.71, 0.22 ], luminance: [ 0.22, 0.67, 0.41 ] };
const cases = [
    { ...varied, coord: [ -0.42, 0.38 ], falloff: 0.81 },
    { ...varied, coord: [ 0.61, -0.23 ], falloff: 0.5, rotation: 0, scale: 0, offset: 0 },
    { ...varied, coord: [ 0, 0 ], falloff: 0.5000005, tileWeights: [ 0.31, 0.38, 0.41 ] },
    { ...varied, coord: [ -0.6, -1.23 ], falloff: 0.499998, scale: 1, scaleRange: [ -1, 0 ] }
];

const fields = [ 'nodeType', 'readOnly', 'intent', 'op', 'method', 'node', 'indexNode', 'nodes',
    'aNode', 'bNode', 'cNode', 'value' ];
function graph( outputs, blend ) {
    const seen = new Map(), nodes = [];
    function encode( value ) {
        if ( value === null || typeof value !== 'object' ) return value;
        if ( Array.isArray( value ) ) return value.map( encode );
        if ( ! value.isNode ) {
            const components = [ 'x', 'y', 'z', 'w' ].filter( key => key in value ).map( key => value[ key ] );
            assert( components.length, 'Unrecognized constant type' );
            return components;
        }
        if ( seen.has( value ) ) return { ref: seen.get( value ) };
        const ref = nodes.length;
        seen.set( value, ref );
        const node = { type: value.type };
        nodes.push( node );
        for ( const key of fields ) if ( Object.hasOwn( value, key ) ) node[ key ] = encode( value[ key ] );
        return { ref };
    }
    const roots = {};
    for ( const [ key, value ] of Object.entries( outputs ) ) roots[ key ] = encode( value );
    roots.blend = encode( blend );
    return { roots, nodes };
}

const expected = cases.map( c => {
    const outputs = hextile.mxHextileCoord( TSL.vec2( ...c.coord ), c.rotation, TSL.vec2( ...c.rotationRange ),
        c.scale, TSL.vec2( ...c.scaleRange ), c.offset, TSL.vec2( ...c.offsetRange ) );
    const weights = c.tileWeights ? TSL.vec3( ...c.tileWeights ) : outputs.weights;
    const blend = hextile.mxHextileComputeBlendWeights( TSL.vec3( ...c.luminance ), weights, c.falloff );
    assert.deepEqual( Object.keys( outputs ), [ 'coords', 'ddx', 'ddy', 'weights' ] );
    for ( const key of [ 'coords', 'ddx', 'ddy' ] ) assert.equal( outputs[ key ].length, 3 );
    return graph( outputs, blend );
} );

if ( probe !== '--oracle-only' ) {
    const stdout = execFileSync( path.resolve( probe ), { input: JSON.stringify( cases ), encoding: 'utf8',
        maxBuffer: 16 * 1024 * 1024 } );
    const actual = JSON.parse( stdout.trim().split( /\r?\n/ ).at( -1 ) );
    assert.equal( actual.length, cases.length );
    for ( const [ i, row ] of expected.entries() ) {
        const a = actual[ i ];
        assert.deepEqual( a.roots, row.roots, 'case ' + i + ' output references' );
        assert.equal( a.nodes.length, row.nodes.length, 'case ' + i + ' node count' );
        for ( const [ j, node ] of row.nodes.entries() ) {
            assert.deepEqual( a.nodes[ j ], node, 'case ' + i + ', node ' + j );
        }
    }
}
console.log( 'MaterialXHextile ' + ( probe === '--oracle-only' ? 'upstream oracle' : 'native parity' ) +
    ' passed for ' + cases.length + ' graphs (' + expected.map( row => row.nodes.length ).join( ', ' ) + ' nodes).' );
