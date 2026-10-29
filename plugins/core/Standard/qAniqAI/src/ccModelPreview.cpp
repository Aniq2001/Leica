#include "ccModelPreview.h"

#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>

ccModelPreview::ccModelPreview( QObject* parent )
    : QObject( parent )
{
	// a token in the page's address: another web page in the browser cannot reach Leica's save without it
	for ( int i = 0; i < 4; ++i ) m_token += QByteArray::number( QRandomGenerator::system()->generate64(), 36 );
}

void ccModelPreview::setContent( const QByteArray& glb, const QJsonObject& info, std::function<QJsonObject( const QJsonObject& )> save )
{
	m_glb  = glb;
	m_info = info;
	m_save = std::move( save );
}

void ccModelPreview::setInfo( const QJsonObject& info )
{
	m_info = info;
}

QUrl ccModelPreview::url()
{
	if ( !m_server )
	{
		m_server = new QTcpServer( this );
		if ( !m_server->listen( QHostAddress::LocalHost, 0 ) ) // (this computer only, any free port)
		{
			delete m_server;
			m_server = nullptr;
			return QUrl();
		}
		connect( m_server, &QTcpServer::newConnection, this, [this]()
		         {
			         while ( QTcpSocket* socket = m_server->nextPendingConnection() )
			         {
				         connect( socket, &QTcpSocket::readyRead, this, [this, socket]() { onReadable( socket ); } );
				         connect( socket, &QTcpSocket::disconnected, this, [this, socket]()
				                  {
					                  m_buffers.remove( socket );
					                  socket->deleteLater();
				                  } );
			         }
		         } );
	}
	return QUrl( QStringLiteral( "http://127.0.0.1:%1/?t=%2" ).arg( m_server->serverPort() ).arg( QString::fromLatin1( m_token ) ) );
}

bool ccModelPreview::dump( const QString& folder, QString& error ) const
{
	QDir().mkpath( folder );
	const QByteArray info = QJsonDocument( m_info ).toJson( QJsonDocument::Indented );
	for ( const auto& file : { std::make_pair( QStringLiteral( "index.html" ), page() ), std::make_pair( QStringLiteral( "model.glb" ), m_glb ),
	                           std::make_pair( QStringLiteral( "info.json" ), info ) } )
	{
		QFile out( QDir( folder ).filePath( file.first ) );
		if ( !out.open( QIODevice::WriteOnly | QIODevice::Truncate ) || out.write( file.second ) != file.second.size() )
		{
			error = QStringLiteral( "Could not write %1." ).arg( QDir::toNativeSeparators( out.fileName() ) );
			return false;
		}
	}
	return true;
}

void ccModelPreview::onReadable( QTcpSocket* socket )
{
	QByteArray& buffer = m_buffers[socket];
	buffer += socket->readAll();
	const int headerEnd = buffer.indexOf( "\r\n\r\n" );
	if ( headerEnd < 0 )
	{
		if ( buffer.size() > 65536 ) socket->abort();
		return; // (the rest of the request is coming)
	}
	const QList<QByteArray> lines = buffer.left( headerEnd ).split( '\n' );
	const QList<QByteArray> request = lines.value( 0 ).trimmed().split( ' ' );
	const QByteArray method = request.value( 0 ), target = request.value( 1 );
	qint64 length = 0;
	QByteArray host;
	for ( const QByteArray& line : lines )
	{
		const QByteArray t = line.trimmed(), lower = t.toLower();
		if ( lower.startsWith( "content-length:" ) ) length = t.mid( 15 ).trimmed().toLongLong();
		if ( lower.startsWith( "host:" ) ) host = t.mid( 5 ).trimmed().toLower();
	}
	if ( length < 0 || length > ( 1 << 20 ) )
	{
		respond( socket, 413, "text/plain", "Too large" );
		return;
	}
	if ( buffer.size() < headerEnd + 4 + length ) return; // (the body is coming)
	const QByteArray body = buffer.mid( headerEnd + 4, static_cast<int>( length ) );
	m_buffers.remove( socket );

	// only this computer's own address (a web page that renamed itself to 127.0.0.1 is turned away) and the token
	const QByteArray port = QByteArray::number( m_server ? m_server->serverPort() : 0 );
	if ( host != "127.0.0.1:" + port && host != "localhost:" + port )
	{
		respond( socket, 403, "text/plain", "Forbidden" );
		return;
	}
	const QUrl url( QStringLiteral( "http://127.0.0.1" ) + QString::fromLatin1( target ) );
	if ( QUrlQuery( url ).queryItemValue( QStringLiteral( "t" ) ).toLatin1() != m_token )
	{
		respond( socket, 403, "text/plain", "Forbidden" );
		return;
	}
	const QString path = url.path();
	if ( method == "GET" && ( path == "/" || path == "/index.html" ) ) respond( socket, 200, "text/html; charset=utf-8", page() );
	else if ( method == "GET" && path == "/model.glb" ) respond( socket, 200, "model/gltf-binary", m_glb );
	else if ( method == "GET" && path == "/info.json" ) respond( socket, 200, "application/json", QJsonDocument( m_info ).toJson( QJsonDocument::Compact ) );
	else if ( method == "POST" && path == "/save" )
	{
		const QJsonObject asked = QJsonDocument::fromJson( body ).object();
		QJsonObject answer;
		if ( m_save ) answer = m_save( asked );
		else answer = QJsonObject{ { "ok", false }, { "message", "Leica has nothing to save here." } };
		respond( socket, 200, "application/json", QJsonDocument( answer ).toJson( QJsonDocument::Compact ) );
	}
	else respond( socket, 404, "text/plain", "Not found" );
}

void ccModelPreview::respond( QTcpSocket* socket, int status, const QByteArray& type, const QByteArray& body )
{
	const QByteArray reason = status == 200 ? "OK" : status == 403 ? "Forbidden" : status == 404 ? "Not Found" : "Error";
	QByteArray head = "HTTP/1.1 " + QByteArray::number( status ) + " " + reason + "\r\nContent-Type: " + type + "\r\nContent-Length: " +
	                  QByteArray::number( body.size() ) + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
	socket->write( head );
	socket->write( body );
	socket->disconnectFromHost();
}

QByteArray ccModelPreview::page()
{
	// (in pieces: a compiler takes at most 16 KB in one string)
	static const char* const html = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Leica Cloud Mapper - model preview</title>
<style>
:root{--red:#c8102e;--ink:#1d232b;--soft:#5b6673;--line:#dfe3e8;--bg:#f4f6f8;--card:#fff;--blue:#1f5fd6}
*{box-sizing:border-box}
body{margin:0;font:14px/1.45 "Segoe UI",system-ui,sans-serif;color:var(--ink);background:var(--bg)}
header{display:flex;align-items:baseline;gap:14px;padding:10px 18px;background:#fff;border-bottom:3px solid var(--red)}
header b{color:var(--red);font-size:17px}
header span{color:var(--soft)}
main{display:grid;grid-template-columns:minmax(0,1fr) 340px;gap:14px;padding:14px;height:calc(100vh - 56px)}
#view{position:relative;border-radius:12px;overflow:hidden;background:#cfd8e3;min-height:320px}
#view canvas{display:block;width:100%;height:100%;touch-action:none}
.tools{position:absolute;left:10px;top:10px;display:flex;gap:6px;flex-wrap:wrap;z-index:2}
.tools button,.seg button{border:1px solid var(--line);background:#fff;border-radius:8px;padding:6px 11px;font:600 13px "Segoe UI",system-ui,sans-serif;cursor:pointer}
.seg{display:inline-flex;border-radius:8px;overflow:hidden;border:1px solid var(--line)}
.seg button{border:0;border-radius:0}
.seg button.on{background:var(--blue);color:#fff}
#note{position:absolute;left:10px;right:10px;bottom:8px;color:#fff;font-size:11px;text-shadow:0 1px 2px #000;z-index:2}
#msg{position:absolute;inset:0;display:flex;align-items:center;justify-content:center;color:var(--soft);font-size:15px;z-index:1}
aside{background:var(--card);border-radius:12px;padding:14px 16px;overflow:auto}
aside p{margin:0 0 6px;color:var(--soft)}
label{display:block;color:var(--soft);font-size:12px;margin:10px 0 4px}
input[type=number]{width:100%;padding:8px 10px;border:1px solid var(--line);border-radius:8px;font:14px "Segoe UI",system-ui,sans-serif}
.row{display:grid;grid-template-columns:1fr 96px;gap:8px;align-items:center}
input[type=range]{width:100%;accent-color:var(--blue)}
.small{display:flex;gap:6px;margin-top:12px}
.small button{flex:1;border:1px solid var(--line);background:#fff;border-radius:8px;padding:7px;cursor:pointer;font:600 12px "Segoe UI",system-ui,sans-serif}
#changes{margin-top:8px;font-size:12px;color:var(--soft)}
.files{background:#f0f4fb;border:1px solid #d6e0f2;border-radius:10px;padding:8px 10px;font-size:12px;word-break:break-all}
.save{display:grid;grid-template-columns:1fr 1fr 1fr;gap:6px;margin-top:12px}
.save button{background:var(--red);color:#fff;border:0;border-radius:8px;padding:10px 6px;font:600 13px "Segoe UI",system-ui,sans-serif;cursor:pointer}
.save button:disabled{opacity:.5;cursor:default}
#status{margin-top:10px;font-size:12px;color:var(--soft);white-space:pre-wrap}
@media (max-width:820px){main{grid-template-columns:1fr;height:auto}#view{height:60vh}}
</style>
<script type="importmap">{"imports":{"three":"https://unpkg.com/three@0.160.0/build/three.module.js","three/addons/":"https://unpkg.com/three@0.160.0/examples/jsm/"}}</script>
</head><body>
<header><b>Leica Cloud Mapper</b><span id="title">Model preview</span></header>
<main>
<div id="view"><div id="msg">Loading the model...</div>
<div class="tools"><div class="seg"><button id="mMove" class="on">Move</button><button id="mTurn">Turn</button><button id="mView">Rotate view</button></div>
<button id="top">Top view</button><button id="home">Reset view</button></div><div id="note"></div></div>
<aside>
<p><b>Check it before ArcGIS Pro.</b> Drag the model to move it (or type its place), turn and resize it here. Save writes the files again with your changes.</p>
<label for="lat">Latitude</label><input id="lat" type="number" step="0.0000001">
<label for="lon">Longitude</label><input id="lon" type="number" step="0.0000001">
<label for="turn">Turn (degrees, clockwise)</label><div class="row"><input id="turnR" type="range" min="-180" max="180" step="0.5"><input id="turn" type="number" step="0.5"></div>
<label for="scale">Scale (%)</label><div class="row"><input id="scaleR" type="range" min="10" max="300" step="1"><input id="scale" type="number" step="1"></div>
<label for="w">Width &middot; X, east (m)</label><input id="w" type="number" step="0.1" min="0.1">
<label for="h">Height &middot; Y, up (m)</label><input id="h" type="number" step="0.1" min="0.1">
<label for="d">Depth &middot; Z, north (m)</label><input id="d" type="number" step="0.1" min="0.1">
<div class="small"><button id="t180">Turn 180&deg;</button><button id="undo">Undo my changes</button></div>
<div id="changes"></div>
<label>Saved from Leica</label><div class="files" id="files">-</div>
<div class="save"><button id="sK">Save KMZ</button><button id="sG">Save GDB</button><button id="sB">Save both</button></div>
<div id="status"></div>
</aside></main>
)HTML";
	static const char* const script1 = R"JS(<script type="module">
import * as THREE from 'three';
import {GLTFLoader} from 'three/addons/loaders/GLTFLoader.js';
import {OrbitControls} from 'three/addons/controls/OrbitControls.js';
const $=id=>document.getElementById(id);
const T=new URLSearchParams(location.search).get('t')||'', tq=T?('?t='+encodeURIComponent(T)):'';
const info=await (await fetch('info.json'+tq)).json();
$('title').textContent=info.name+(info.system?'  ·  '+info.system:'');
document.title=info.name+' - preview';
const R=Math.PI/180, lat0=info.lat, lon0=info.lon;
// metres in a degree there
const mLat=111132.92-559.82*Math.cos(2*lat0*R)+1.175*Math.cos(4*lat0*R), mLon=111412.84*Math.cos(lat0*R)-93.5*Math.cos(3*lat0*R);
const start={lat:lat0,lon:lon0,turn:0,k:1,rx:1,ry:1,rz:1};
let st={...start};
const view=$('view'), renderer=new THREE.WebGLRenderer({antialias:true});
renderer.setPixelRatio(Math.min(2,devicePixelRatio));
renderer.outputColorSpace=THREE.SRGBColorSpace;
view.appendChild(renderer.domElement);
const scene=new THREE.Scene(); scene.background=new THREE.Color(0xcfd8e3);
scene.add(new THREE.HemisphereLight(0xffffff,0x8899aa,2.2));
const sun=new THREE.DirectionalLight(0xffffff,1.4); sun.position.set(-80,160,60); scene.add(sun);
const size=Math.max(info.east,info.north,info.up,10);
const camera=new THREE.PerspectiveCamera(45,1,0.5,size*80);
const controls=new OrbitControls(camera,renderer.domElement); controls.enableDamping=true; controls.maxPolarAngle=Math.PI*0.495;
// the satellite photo round it (Esri World Imagery tiles), each tile laid in metres from the model's place
const Z=19, n=2**Z, range=Math.max(150,size*2.5);
const tx=x=>(x+180)/360*n, ty=y=>(1-Math.log(Math.tan(y*R)+1/Math.cos(y*R))/Math.PI)/2*n;
const lonOf=x=>x/n*360-180, latOf=y=>Math.atan(Math.sinh(Math.PI*(1-2*y/n)))/R;
const base=new THREE.Mesh(new THREE.PlaneGeometry(range*2.6,range*2.6),new THREE.MeshLambertMaterial({color:0xb9c3cc}));
base.rotation.x=-Math.PI/2; base.position.y=-0.08; scene.add(base);
const loader=new THREE.TextureLoader(); loader.setCrossOrigin('anonymous');
const X0=Math.floor(tx(lon0-range/mLon)), X1=Math.floor(tx(lon0+range/mLon)), Y0=Math.floor(ty(lat0+range/mLat)), Y1=Math.floor(ty(lat0-range/mLat));
$('note').textContent='Satellite photo: Esri, Maxar, Earthstar Geographics, and the GIS User Community';
for(let x=X0;x<=X1;x++)for(let y=Y0;y<=Y1;y++){
  const w=(lonOf(x)-lon0)*mLon, e=(lonOf(x+1)-lon0)*mLon, no=-(latOf(y)-lat0)*mLat, so=-(latOf(y+1)-lat0)*mLat;
  const mat=new THREE.MeshBasicMaterial({color:0xffffff});
  loader.load(`https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/${Z}/${y}/${x}`,
    t=>{t.colorSpace=THREE.SRGBColorSpace;mat.map=t;mat.needsUpdate=true;},undefined,
    ()=>{$('note').textContent='The satellite photo needs the internet - the model and its sizes still show.';mat.color.set(0xb9c3cc);});
  const tile=new THREE.Mesh(new THREE.PlaneGeometry(e-w,so-no),mat);
  tile.rotation.x=-Math.PI/2; tile.position.set((w+e)/2,0,(no+so)/2); scene.add(tile);
}
// the model: its middle over the place, its lowest corner on the ground (glTF: x east, y up, z south)
const holder=new THREE.Group(), inner=new THREE.Group(); holder.add(inner); scene.add(holder);
try{
  const gltf=await new GLTFLoader().loadAsync('model.glb'+tq);
  const obj=gltf.scene, box=new THREE.Box3().setFromObject(obj), c=box.getCenter(new THREE.Vector3());
  obj.position.set(-c.x,-box.min.y,-c.z);
  obj.traverse(o=>{if(o.isMesh&&o.material){o.material.side=THREE.DoubleSide;}});
  inner.add(obj); $('msg').remove();
}catch(err){$('msg').textContent='The model could not be shown: '+err;}
)JS";
	static const char* const script2 = R"JS(
function home(){const p=holder.position;camera.position.set(p.x+size*1.3,size*1.1,p.z+size*1.6);controls.target.set(p.x,info.up*0.3,p.z);controls.update();}
function topView(){const p=holder.position;camera.position.set(p.x,size*3.2,p.z+0.01);controls.target.set(p.x,0,p.z);controls.update();}
const wrap=a=>{a=((a+180)%360+360)%360-180;return Math.round(a*100)/100;};
const fix=(v,k)=>Number(v.toFixed(k));
function apply(skip){
  holder.position.set((st.lon-lon0)*mLon,0,-(st.lat-lat0)*mLat);
  holder.rotation.y=-(info.heading+st.turn)*R;
  inner.scale.set(st.k*st.rx,st.k*st.ry,st.k*st.rz);
  const put=(id,v)=>{if(id!==skip)$(id).value=v;};
  put('lat',fix(st.lat,7)); put('lon',fix(st.lon,7)); put('turn',fix(st.turn,1)); put('turnR',st.turn);
  put('scale',Math.round(st.k*100)); put('scaleR',Math.round(st.k*100));
  put('w',fix(info.east*st.k*st.rx,1)); put('h',fix(info.up*st.k*st.ry,1)); put('d',fix(info.north*st.k*st.rz,1));
  const moved=Math.hypot(holder.position.x,holder.position.z), same=moved<0.01&&Math.abs(st.turn)<0.01&&Math.abs(st.k*st.rx-1)<1e-4&&Math.abs(st.k*st.ry-1)<1e-4&&Math.abs(st.k*st.rz-1)<1e-4;
  $('changes').textContent=same?'As Leica saved it.':`Changed: moved ${moved.toFixed(1)} m, turned ${st.turn.toFixed(1)}°, size ${Math.round(st.k*st.rx*100)} / ${Math.round(st.k*st.ry*100)} / ${Math.round(st.k*st.rz*100)} % (X / Y / Z) - Save to put it in the files.`;
}
const num=id=>parseFloat($(id).value);
const on=(id,f)=>$(id).addEventListener('input',()=>{const v=num(id);if(Number.isFinite(v)){f(v);apply(id);}});
on('lat',v=>st.lat=v); on('lon',v=>st.lon=v);
on('turn',v=>st.turn=wrap(v)); on('turnR',v=>st.turn=v);
on('scale',v=>{if(v>0)st.k=v/100;}); on('scaleR',v=>st.k=v/100);
on('w',v=>{if(v>0)st.rx=v/(info.east*st.k);}); on('h',v=>{if(v>0)st.ry=v/(info.up*st.k);}); on('d',v=>{if(v>0)st.rz=v/(info.north*st.k);});
$('t180').onclick=()=>{st.turn=wrap(st.turn+180);apply();};
$('undo').onclick=()=>{st={...start};apply();};
$('top').onclick=topView; $('home').onclick=home;
// drag the model to move it, or across to turn it
let mode='move';
function setMode(m){mode=m;for(const [id,k] of [['mMove','move'],['mTurn','turn'],['mView','view']])$(id).classList.toggle('on',k===m);
  controls.enableRotate=m==='view';controls.enablePan=m==='view';}
$('mMove').onclick=()=>setMode('move'); $('mTurn').onclick=()=>setMode('turn'); $('mView').onclick=()=>setMode('view'); setMode('move');
const ray=new THREE.Raycaster(), plane=new THREE.Plane(new THREE.Vector3(0,1,0),0), hit=new THREE.Vector3();
let drag=null;
function groundAt(e){const r=renderer.domElement.getBoundingClientRect();
  ray.setFromCamera(new THREE.Vector2((e.clientX-r.left)/r.width*2-1,-((e.clientY-r.top)/r.height)*2+1),camera);
  return ray.ray.intersectPlane(plane,hit)?hit.clone():null;}
renderer.domElement.addEventListener('pointerdown',e=>{if(mode==='view'||e.button!==0)return;
  drag={x:e.clientX,at:groundAt(e),lat:st.lat,lon:st.lon,turn:st.turn};renderer.domElement.setPointerCapture(e.pointerId);});
renderer.domElement.addEventListener('pointermove',e=>{if(!drag)return;
  if(mode==='move'){const g=groundAt(e);if(g&&drag.at){st.lon=drag.lon+(g.x-drag.at.x)/mLon;st.lat=drag.lat-(g.z-drag.at.z)/mLat;}}
  else st.turn=wrap(drag.turn+(e.clientX-drag.x)*0.4);
  apply();});
renderer.domElement.addEventListener('pointerup',()=>{drag=null;});
// the files Leica saved, and saving them again with the changes
function showFiles(files){$('files').textContent=files&&files.length?files.join('\n'):'-';}
showFiles(info.files);
setInterval(async()=>{try{const i=await (await fetch('info.json'+tq)).json();showFiles(i.files);}catch(e){}},4000);
async function save(formats){
  const b=['sK','sG','sB'].map($); b.forEach(x=>x.disabled=true); $('status').textContent='Saving in Leica...';
  try{
    const r=await fetch('save'+tq,{method:'POST',headers:{'Content-Type':'application/json'},
      body:JSON.stringify({formats,placement:{lat:st.lat,lon:st.lon,turn:st.turn,sx:st.k*st.rx,sy:st.k*st.ry,sz:st.k*st.rz}})});
    const a=await r.json(); $('status').textContent=a.message; if(a.files)showFiles(a.files);
  }catch(e){$('status').textContent='Leica did not answer - is it still open? ('+e.message+')';}
  finally{b.forEach(x=>x.disabled=false);}
}
$('sK').onclick=()=>save(['kmz']); $('sG').onclick=()=>save(['gdb']); $('sB').onclick=()=>save(['kmz','gdb']);
function resize(){const r=view.getBoundingClientRect();renderer.setSize(r.width,r.height,false);camera.aspect=r.width/Math.max(1,r.height);camera.updateProjectionMatrix();}
new ResizeObserver(resize).observe(view); resize(); apply(); home();
renderer.setAnimationLoop(()=>{controls.update();renderer.render(scene,camera);});
</script>
</body></html>
)JS";
	return QByteArray( html ) + QByteArray( script1 ) + QByteArray( script2 );
}
