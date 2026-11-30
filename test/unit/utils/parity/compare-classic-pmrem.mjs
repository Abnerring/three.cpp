import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { pathToFileURL } from 'node:url';

const [ upstreamArg, executable ] = process.argv.slice( 2 );
if ( ! upstreamArg || ! executable ) {
	throw new Error( 'Usage: compare-classic-pmrem.mjs <pinned> <probe|--oracle-only>' );
}
const upstream = path.resolve( upstreamArg );
const lock = JSON.parse( fs.readFileSync( new URL( '../../../../upstream.json', import.meta.url ) ) );
assert.equal( execFileSync( 'git', [ '-C', upstream, 'rev-parse', 'HEAD' ], { encoding: 'utf8' } ).trim(), lock.commit );
assert.equal( execFileSync( 'git', [ '-C', upstream, 'status', '--porcelain', '--untracked-files=no', '--', 'src' ], { encoding: 'utf8' } ).trim(), '' );
const load = file => import( pathToFileURL( path.join( upstream, 'src', file + '.js' ) ) );
const [
	{ PMREMGenerator }, { Scene }, { Color }, { Vector3 }, { Texture }, { CubeTexture },
	{ CubeRefractionMapping, EquirectangularReflectionMapping, WebGLCoordinateSystem }
] = await Promise.all( [
	'extras/PMREMGenerator', 'scenes/Scene', 'math/Color', 'math/Vector3', 'textures/Texture', 'textures/CubeTexture', 'constants'
].map( load ) );

const expected = [];
function row( kind, value ) {
	expected.push( JSON.parse( JSON.stringify( [ kind, value ] ) ) );
}

function metadata() {
	const descriptors = Object.getOwnPropertyNames( PMREMGenerator.prototype ).map( key => {
		const { value, writable, enumerable, configurable } = Object.getOwnPropertyDescriptor( PMREMGenerator.prototype, key );
		return [ key, value.name, value.length, writable, enumerable, configurable, value.toString() ];
	} );
	const { value: roughness, enumerable } = Object.getOwnPropertyDescriptor( PMREMGenerator, 'lodToRoughness' );
	const values = [ [ 0, 5 ], [ 1, 5 ], [ 4, 5 ], [ 5, 5 ], [ 1, 0 ], [ 8, 5 ], [] ].map( args => roughness( ...args ) );
	let missingNew;
	try {
		PMREMGenerator();
	} catch ( error ) {
		missingNew = error.name;
	}
	row( 'metadata', [ PMREMGenerator.name, PMREMGenerator.length, true, descriptors, roughness.length, enumerable,
		roughness.toString(), values, missingNew ] );
}

function traceId( values, value ) {
	if ( value === undefined || value === null ) return value;
	const index = values.indexOf( value );
	if ( index !== -1 ) return index;
	return values.push( value ) - 1;
}

function flags( renderer ) {
	return [ renderer.autoClear, renderer.autoClearColor, renderer.autoClearDepth, renderer.autoClearStencil, renderer.xr.enabled ];
}

function rgb( color ) {
	return color == null ? color : [ color.r, color.g, color.b ];
}

function run( mode ) {
	const trace = [], shaders = {}, previous = { label: 'previous' }, targets = [ previous ], textures = [];
	let current = previous, activeFace = 4, activeLod = 2;
	function recordShader( material ) {
		if ( ! Object.hasOwn( shaders, material.name ) ) {
			shaders[ material.name ] = [ material.vertexShader, material.fragmentShader, material.side,
				material.blending, material.depthTest, material.depthWrite ];
		}
	}
	const renderer = {
		coordinateSystem: WebGLCoordinateSystem,
		isWebGLRenderer: true,
		xr: { enabled: true },
		autoClear: false,
		autoClearColor: true,
		autoClearDepth: false,
		autoClearStencil: false,
		state: { buffers: { depth: { getReversed: () => false } } },
		getRenderTarget: () => current,
		getActiveCubeFace: () => activeFace,
		getActiveMipmapLevel: () => activeLod,
		setRenderTarget( target, face, lod ) {
			current = target;
			activeFace = face;
			activeLod = lod;
			if ( target === previous ) {
				trace.push( [ 'set', 0, face, lod ] );
			} else {
				trace.push( [ 'set', traceId( targets, target ), face, lod, target.width, target.viewport.toArray(),
					target.texture.mipmapsAutoUpdate, traceId( textures, target.texture ) ] );
			}
		},
		getClearColor( color ) {
			trace.push( [ 'clearColor' ] );
			return color.setRGB( .125, .25, .5 );
		},
		compile( mesh, camera ) {
			recordShader( mesh.material );
			trace.push( [ 'compile', mesh.material.name, camera.isPerspectiveCamera ] );
		},
		render( meshOrScene, camera ) {
			if ( mode === 'throw' && activeFace === 2 ) {
				trace.push( [ 'throw', activeFace, activeLod ] );
				throw new TypeError( 'recording renderer rejected face' );
			}
			if ( meshOrScene.isScene ) {
				trace.push( [ 'capture', activeFace, activeLod, flags( this ), rgb( meshOrScene.background ),
					camera.parent.position.toArray(), camera.near, camera.far ] );
				return;
			}
			const { material, geometry } = meshOrScene;
			const { uniforms } = material;
			recordShader( material );
			const parameters = [ 'roughness', 'lodBias', 'sourceLod', 'sigma', 'flipEnvMap' ].map( key => uniforms[ key ]?.value );
			trace.push( [ 'draw', activeFace, activeLod, material.name, traceId( textures, uniforms.envMap.value ),
				parameters, geometry.isBufferGeometry, camera.isPerspectiveCamera ] );
		}
	};

	const generator = new PMREMGenerator( renderer );
	let scene, output, outcome = 'ok';
	try {
		if ( [ 'scene', 'blur', 'throw' ].includes( mode ) ) {
			scene = new Scene();
			if ( mode === 'blur' ) {
				scene.background = new Color( .2, .4, .6 );
				output = generator.fromScene( scene, 7, .25, 11, { size: 520, position: new Vector3( 2, 3, 4 ) } );
			} else {
				output = generator.fromScene( scene );
			}
		} else {
			for ( const method of [ 'compileCubemapShader', 'compileEquirectangularShader' ] ) {
				generator[ method ]();
				generator[ method ]();
			}
			if ( mode === 'cube' ) {
				const texture = new CubeTexture( [ { image: { width: 300 } } ], CubeRefractionMapping );
				traceId( textures, texture );
				output = generator.fromCubemap( texture );
				trace.push( [ 'reuse', generator.fromCubemap( texture, output ) === output ] );
			} else {
				const texture = new Texture( { width: 1030, height: 515 } );
				texture.mapping = EquirectangularReflectionMapping;
				traceId( textures, texture );
				output = generator.fromEquirectangular( texture );
			}
		}
	} catch ( error ) {
		outcome = error.name;
	}

	function watch( resource, name ) {
		if ( resource == null ) return;
		resource.addEventListener( 'dispose', function ( event ) {
			trace.push( [ 'dispose', name, event.target === this ] );
		} );
	}
	for ( const member of [ '_sourceTarget', '_cubemapMaterial', '_equirectMaterial', '_blurMaterial', '_ggxMaterial', '_integrationMaterial' ] ) {
		watch( generator[ member ], member );
	}
	watch( generator._boxMesh.geometry, 'geometry' );
	watch( output, 'output' );
	generator.dispose();

	let targetInfo = [];
	if ( output ) {
		const { texture } = output;
		targetInfo = [ traceId( targets, output ), output.width, output.height, output.depthBuffer, texture.name,
			texture.isPMREMTexture, texture.generateMipmaps, texture.pmremVersion,
			texture.mipmaps.map( ({ width, height }) => [ width, height ] ), output.viewport.toArray() ];
	}
	row( mode, [ outcome, [ trace, shaders, targetInfo, flags( renderer ), traceId( targets, current ), activeFace, activeLod,
		current === previous, generator._cubeSize, generator._sourceTarget?.depthBuffer, rgb( scene?.background ) ] ] );
}

metadata();
for ( const mode of [ 'equirectangular', 'cube', 'scene', 'blur', 'throw' ] ) run( mode );

for ( const [ kind, payload ] of expected.slice( 1 ) ) {
	const [ outcome, [ trace ] ] = payload;
	assert.equal( outcome, kind === 'throw' ? 'TypeError' : 'ok', kind );
	const count = action => trace.filter( entry => entry[ 0 ] === action ).length;
	assert.equal( count( 'draw' ), { equirectangular: 42, cube: 84, scene: 36, blur: 54, throw: 0 }[ kind ], kind );
	assert.equal( count( 'capture' ), { equirectangular: 0, cube: 0, scene: 6, blur: 6, throw: 2 }[ kind ], kind );
}

function compare( actual, wanted, context ) {
	if ( typeof wanted === 'number' && typeof actual === 'number' ) {
		assert.ok( Math.abs( actual - wanted ) <= 1e-12 * Math.max( 1, Math.abs( wanted ) ), context + ': ' + actual + ' != ' + wanted );
	} else if ( Array.isArray( wanted ) ) {
		assert.ok( Array.isArray( actual ), context );
		assert.equal( actual.length, wanted.length, context );
		wanted.forEach( ( value, index ) => compare( actual[ index ], value, context + '[' + index + ']' ) );
	} else if ( wanted !== null && typeof wanted === 'object' ) {
		assert.ok( actual !== null && typeof actual === 'object' && ! Array.isArray( actual ), context );
		assert.deepEqual( Object.keys( actual ).sort(), Object.keys( wanted ).sort(), context );
		Object.entries( wanted ).forEach( ( [ key, value ] ) => compare( actual[ key ], value, context + '.' + key ) );
	} else {
		assert.equal( actual, wanted, context );
	}
}

if ( executable !== '--oracle-only' ) {
	const native = execFileSync( path.resolve( executable ), { encoding: 'utf8', maxBuffer: 8 * 1024 * 1024 } )
		.trim().split( /\r?\n/ ).map( line => JSON.parse( line ) );
	assert.equal( native.length, expected.length );
	expected.forEach( ( value, index ) => compare( native[ index ], value, value[ 0 ] ) );
}
console.log( 'Classic PMREM ' + ( executable === '--oracle-only' ? 'pinned oracle' : 'source parity' ) +
	' passed: ' + expected.length + ' scenarios' );
