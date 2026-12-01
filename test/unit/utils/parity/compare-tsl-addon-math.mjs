import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [ upstream, executable ] = process.argv.slice( 2 );
const lock = JSON.parse( readFileSync( new URL( '../../../../upstream.json', import.meta.url ) ) );
const gitEnv = { ...process.env };
delete gitEnv.GIT_CONFIG_COUNT;
assert.equal( execFileSync( 'git', [ '-C', upstream, 'rev-parse', 'HEAD' ], { encoding: 'utf8', env: gitEnv } ).trim(), lock.commit );

const load = name => import( pathToFileURL( path.join( upstream, name ) ) );
const TSL = await load( 'build/three.tsl.js' );
const modules = await Promise.all( [
    'math/curlNoise', 'math/voronoiNoise', 'display/Sepia', 'display/BleachBypass'
].map( name => load( 'examples/jsm/tsl/' + name + '.js' ) ) );
// ES module namespace keys are sorted. Use the source declaration order for both probes.
const names = [
    [ 'permute', 'snoise', 'snoiseVec3', 'curlNoise' ],
    [ 'hash2d', 'voronoi2d', 'hash3d', 'voronoi3d' ],
    [ 'sepia' ],
    [ 'bleach' ]
];
const shaders = new Map();
for ( let i = 0; i < modules.length; ++ i ) {
    assert.deepEqual( Object.keys( modules[ i ] ).sort(), [ ...names[ i ] ].sort() );
    for ( const name of names[ i ] ) shaders.set( modules[ i ][ name ].shaderNode, name );
}

function withStack( body ) {
    const previous = TSL.getCurrentStack(), stack = TSL.stack();
    TSL.setCurrentStack( stack );
    try {
        return body( stack );
    } finally {
        TSL.setCurrentStack( previous );
    }
}

function encodeGraph( output, statements ) {
    const visited = new Map(), objects = [];

    function graph( value ) {
        if ( value == null ) return null;
        if ( typeof value !== 'object' ) return value;
        if ( shaders.has( value ) ) return shaders.get( value );
        if ( visited.has( value ) ) return { ref: visited.get( value ) };
        const ref = objects.length;
        visited.set( value, ref );
        objects.push( null );
        if ( Array.isArray( value ) ) objects[ ref ] = value.map( graph );
        else if ( ! value.isNode ) objects[ ref ] = [ 'x', 'y', 'z', 'w' ].filter( key => value[ key ] !== undefined ).map( key => graph( value[ key ] ) );
        else objects[ ref ] = nodeFields( value );
        return { ref };
    }

    function nodeFields( value ) {
        const result = {};
        const keys = [ 'nodeType', 'method', 'op', 'components', 'convertTo', 'readOnly', 'node',
            'nodes', 'aNode', 'bNode', 'cNode', 'targetNode', 'sourceNode', 'value', 'rawInputs', 'shaderNode' ];
        for ( const key of keys ) {
            if ( Object.hasOwn( value, key ) && value[ key ] !== undefined ) result[ key ] = graph( value[ key ] );
        }
        if ( Object.hasOwn( value, 'params' ) && value.params.length === 2 && typeof value.params[ 1 ] === 'function' ) {
            const [ config, body ] = value.params;
            const index = config.name === 'x' ? - 1 : config.name === 'y' ? 0 : 1;
            result.loop = withStack( stack => {
                body( { [ config.name ]: TSL.int( index ) } );
                return [ graph( config.start ), graph( config.end ), config.name, config.condition, graph( stack.nodes ) ];
            } );
        }
        return result;
    }

    return { output: graph( output ), statements: graph( statements ), objects };
}

function compareGraph( actual, expected, label ) {
    const compared = new Set();
    const isRef = value => value != null && typeof value === 'object' && Object.hasOwn( value, 'ref' );
    function compare( left, right, location ) {
        if ( isRef( left ) && isRef( right ) ) {
            const pair = left.ref + ':' + right.ref;
            if ( compared.has( pair ) ) return;
            compared.add( pair );
            compare( actual.objects[ left.ref ], expected.objects[ right.ref ], location );
        } else if ( left != null && right != null && typeof left === 'object' && typeof right === 'object' ) {
            assert.equal( Array.isArray( left ), Array.isArray( right ), location );
            const keys = Object.keys( left ).sort();
            assert.deepEqual( keys, Object.keys( right ).sort(), location );
            for ( const key of keys ) compare( left[ key ], right[ key ], location + '.' + key );
        } else {
            assert.deepEqual( left, right, location );
        }
    }
    compare( actual.output, expected.output, label + '.output' );
    compare( actual.statements, expected.statements, label + '.statements' );
}

function normalizeLayout( layout ) {
    // The generated suffix depends on all nodes initialized earlier in the process.
    return /^fn\d+$/.test( layout?.name ) ? { ...layout, name: 'fn' } : layout;
}

const rows = [];
for ( const [ shader, name ] of shaders ) {
    const input = name === 'permute' || name === 'sepia' || name === 'bleach'
        ? TSL.vec4( 0.125, 0.25, 0.5, 0.75 )
        : name === 'hash2d' || name === 'voronoi2d' ? TSL.vec2( 0.125, 0.25 )
            : TSL.vec3( 0.125, 0.25, 0.5 );
    const inputs = [ input ];
    if ( name === 'voronoi2d' || name === 'voronoi3d' ) inputs.push( TSL.float( 1.5 ) );
    for ( let trial = 0; trial < ( name === 'bleach' ? 2 : 1 ); ++ trial ) {
        if ( trial ) inputs.push( TSL.float( 0.25 ) );
        const { jsFunc, layout = null } = shader;
        rows.push( withStack( stack => {
            const output = jsFunc( inputs );
            return { name, source: jsFunc.toString(), layout, ...encodeGraph( output, stack.nodes ) };
        } ) );
    }
}

if ( executable === '--oracle-only' ) {
    console.log( 'Pinned TSL addon oracle passed ' + rows.length + ' graph cases' );
} else {
    const stdout = execFileSync( executable, [], { encoding: 'utf8', maxBuffer: 32 * 1024 * 1024 } );
    const actual = JSON.parse( stdout.trim().split( /\r?\n/ ).at( - 1 ) );
    assert.deepEqual( actual.modules, names );
    assert.equal( actual.rows.length, rows.length );
    for ( let i = 0; i < rows.length; ++ i ) {
        const expected = rows[ i ], row = actual.rows[ i ], label = expected.name + '[' + i + ']';
        for ( const key of [ 'name', 'source' ] ) assert.deepEqual( row[ key ], expected[ key ], label + '.' + key );
        assert.deepEqual( normalizeLayout( row.layout ), normalizeLayout( expected.layout ), label + '.layout' );
        compareGraph( row, expected, label );
    }
    console.log( 'TSL addon parity passed ' + rows.length + ' graph cases' );
}
