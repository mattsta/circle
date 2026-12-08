"""Compare independently compiled firmware and Python wire implementations."""

import shutil
import struct
from pathlib import Path

from circle.garden import Garden
from circle.instruments import LoomControl, TraceView
from circle.metrics.codec import packets as metric_packets
from circle.metrics.layout import Page
from circle.metrics.model import MetricSpec
from circle.protocol import Frame, Kind
from circle.workspace import new_run, run, write_json


def check(root: Path) -> Path:
    compiler = shutil.which("clang++") or shutil.which("c++")
    if compiler is None:
        raise RuntimeError("Protocol conformance requires a host C++ compiler.")
    artifact = new_run(root, "wire-conformance")
    source = artifact / "check.cpp"
    metric_meta, metric_charts = metric_packets(
        0,
        123,
        1,
        {
            "spec": MetricSpec(
                "system.cpu", "localhost", "CPU", "%", 2, low="0", high="100"
            ).__dict__,
            "quality": "ok",
            "value": "12.50",
            "age_ms": 100,
        },
        {"bins": [["12.50", "12.50"], *([None] * 31)]},
        0,
    )
    dashboard_pages = [
        Page("SYSTEM", "system", (0, 1, 2)).packet(123, 0, 2),
        Page("NETWORK", "network", (3, 4, 5)).packet(123, 1, 2),
    ]
    dashboard_meta = []
    dashboard_charts = []
    for slot, (label, unit, value) in enumerate(
        (
            ("CPU", "%", "26.3"),
            ("MEMORY", "%", "68.2"),
            ("DISK", "%", "1.4"),
            ("NET RX", "B/s", "1000"),
            ("NET TX", "B/s", "250"),
            ("WIFI RSSI", "dBm", "-38"),
        )
    ):
        spec = MetricSpec(
            f"test.{slot}",
            "test",
            label,
            unit,
            1 if slot < 3 else 0,
            low="0" if slot < 3 else None,
            high="100" if slot < 3 else None,
        )
        meta, charts = metric_packets(
            slot,
            123,
            1,
            {"spec": spec.__dict__, "quality": "ok", "value": value, "age_ms": 100},
            {"bins": [[value, value]] * 32},
            0,
            bounds=None if slot < 3 else (0, 1050),
        )
        dashboard_meta.append(meta)
        if slot in (0, 1, 3, 4):
            dashboard_charts.append(charts)
    source.write_text("""#include <CircleWire.h>
#include <CircleGarden.h>
#include <CircleGardenMotion.h>
#include <CircleGalleryModel.h>
#include <CircleGardenGroup.h>
#include <CircleParticles.h>
#include <CircleConsole.h>
#include <CircleGardenSettings.h>
#include <CircleRadioMetadata.h>
#include <bike_conformance.h>
#include <cstdio>
#include <string>
#include <vector>
#include <CircleGalleryRender.h>
struct Canvas {
  int lines=0,texts=0;
  void fillScreen(int) {} void setTextSize(int) {} void setTextColor(int,int) {}
  void setCursor(int,int) {} void print(const char*) {++texts;}
  void drawCircle(int,int,int,int) {} void fillCircle(int,int,int,int) {}
  void drawLine(int,int,int,int,int) {++lines;}
};
struct Probe : Canvas {
  struct Text {std::string value;int x,y,size;};std::vector<Text> labels;
  int x=0,y=0,size=2;
  void fillScreen(int) {labels.clear();}
  void setCursor(int a,int b) {x=a;y=b;}
  void setTextSize(int s) {size=s;}
  void print(const char* value) {labels.push_back({value,x,y,size});}
  bool fits() const {
    for(const auto& label:labels) {
      if(label.size!=2 || label.value=="B/s" || label.value=="%")return false;
      int right=label.x+int(label.value.size())*6*label.size-1,bottom=label.y+8*label.size-1;
      int xs[]={label.x,right},ys[]={label.y,bottom};
      for(int x:xs)for(int y:ys)if((x-120)*(x-120)+(y-120)*(y-120)>119*119)return false;
    }
    return true;
  }
  bool contains(const char* prefix) const {for(const auto& label:labels)if(label.value.find(prefix)==0)return true;return false;}
};
int main() {
  circle::Header h{circle::Kind::State,0,256,1,0x01020304,65535,0xfffffffe};
  uint8_t payload[]={0,1,0,255}, out[250];
  size_t size=circle::encode(h,payload,4,out,sizeof(out));
  circle::View decoded{};
  if (!size || !circle::decode(out,size,decoded) || decoded.header.session!=h.session || decoded.size!=4) return 1;
  for (size_t i=0;i<size;++i) std::printf("%02x",out[i]);
  std::puts("");
  out[5]^=1;
  if (circle::decode(out,size,decoded)) return 2;
  if (circle::encode(h,payload,227,out,sizeof(out))) return 3;
  circle::garden::State garden;
  garden.seed=42; garden.phase=.25f; garden.frequency=.75f; garden.pulse=1;
  garden.encode(out);
  for (int i=0;i<24;++i) std::printf("%02x",out[i]);
  std::puts("");
  circle::garden::State peer;
  if (!peer.decode(out,24) || peer.seed!=42 || peer.decode(out,12)) return 4;
  garden.encodeLegacy(out);
  for (int i=0;i<13;++i) std::printf("%02x",out[i]);
  std::puts("");
  if (!peer.decode(out,13)) return 5;
  out[0]=3; if (peer.decode(out,13)) return 10;
  garden.rotate(10000); if (garden.frequency!=4) return 6;
  garden.rotate(-10000); if (garden.frequency!=.05f) return 7;
  float start=garden.phase;
  garden.step(.1f,false,0);
  if (garden.phase==start || garden.pulse>=1 || garden.phase<0 || garden.phase>=1) return 8;
  for (int i=0;i<1000;++i) garden.step(.01f,true,.4f);
  if (!isfinite(garden.phase) || garden.phase<0 || garden.phase>=1) return 9;
  circle::garden::State race,duet,repel;
  race.mode=circle::garden::Mode::Race; repel.mode=circle::garden::Mode::Repel;
  race.step(.1f,true,.25f); duet.step(.1f,true,.25f); repel.step(.1f,true,.25f);
  if (!(duet.phase>race.phase && race.phase>repel.phase)) return 11;
  circle::PressGesture button;
  button.update(true,0); button.update(true,35); button.update(false,100);
  if(button.update(false,135)!=circle::PressGesture::Short) return 12;
  button.update(true,200); button.update(true,235); button.clutch(); button.update(false,300);
  if(button.update(false,335)!=circle::PressGesture::None) return 13;
  button.update(true,400); button.update(true,435);
  if(button.update(true,1535)!=circle::PressGesture::Long || button.update(true,1600)!=circle::PressGesture::None) return 14;
  circle::RadioMaterial signal;
  if(signal.valid(0)) return 15;
  signal.calibrate(0);
  for(uint32_t t=0;t<10000;t+=100) signal.sample(t%200?-80:-40,t);
  signal.tick(10000,.1f);
  if(!signal.calibrationAccepted || !signal.valid(10000)) return 16;
  signal.tick(12000,.1f); if(signal.fresh) return 17;
  circle::garden::Group group;
  uint8_t snapshot[24]; circle::garden::State member; member.phase=.25f; member.encode(snapshot);
  for(uint16_t id=2;id<=16;++id) {
    uint8_t mac[6]={2,0,0,0,0,uint8_t(id)};
    if(!group.hello(1,id,mac,id,0) || !group.snapshot(id,mac,id,65535,snapshot,24,0)) return 18;
    if(!group.snapshot(id,mac,id,0,snapshot,24,1) || group.snapshot(id,mac,id,65535,snapshot,24,2)) return 19;
  }
  uint8_t other[6]={2,0,0,0,0,99};
  if(group.freshCount(10)!=15 || group.freshCount(600)!=0 || group.hello(1,17,other,17,10)) return 20;
  if(group.hello(1,2,other,2,10) || group.hello(1,1,other,1,10)) return 21;
  circle::garden::State local;
  if(fabsf(group.influence(local,1)-1)>1e-5f) return 22;
  if(!group.hello(1,2,other,99,6000) || !group.snapshot(2,other,99,1,snapshot,24,6000)) return 23;
  circle::garden::Particles particles; particles.reset(99);
  circle::garden::Attractor wells[16];
  for(int i=0;i<16;++i)wells[i]={cosf(i)*.6f,sinf(i)*.6f,8,uint16_t(i+1)};
  for(int step=0;step<1000;++step)particles.step(.016f,wells,16,.5f);
  for(const auto& p:particles.items)if(!isfinite(p.x) || !isfinite(p.vx) || p.x*p.x+p.y*p.y>.885f || p.vx*p.vx+p.vy*p.vy>4.01f) return 24;
  uint8_t settings[circle::garden::SettingsSize];
  member.pressed=true; member.touching=true; member.momentum=1; member.pulse=1;
  circle::garden::encodeSettings(member,true,.12f,-80,-40,settings);
  bool enabled=false; float brightness=0; int8_t low=0,high=0; circle::garden::State restored;
  if(!circle::garden::decodeSettings(settings,sizeof(settings),restored,enabled,brightness,low,high) || restored.momentum || restored.touching || restored.pressed || restored.pulse || !enabled) return 25;
  settings[8]^=1; if(circle::garden::decodeSettings(settings,sizeof(settings),restored,enabled,brightness,low,high)) return 26;
  bool calibrated=false;
  circle::garden::encodeSettings(member,true,.12f,-80,-40,settings,true);
  if(!circle::garden::decodeSettings(settings,sizeof(settings),restored,enabled,brightness,low,high,&calibrated) || !calibrated) return 33;
  settings[2]=2; settings[31]=0; circle::write16(settings+32,circle::crc16(settings,32));
  if(!circle::garden::decodeSettings(settings,sizeof(settings),restored,enabled,brightness,low,high,&calibrated) || calibrated) return 34;
  circle::Console console; circle::Console::Request request;
  const char* command="@1:2 pulse\\n";
  for(const char* p=command;*p;++p)if(console.feed(*p)) {
    if(!console.request(request) || request.id!=1 || request.session!=2) return 27;
    console.remember(request,true); if(console.prior(request)!=1) return 28;
    ++request.hash; if(console.prior(request)!=-2) return 29;
  }
  for(int i=0;i<200;++i)console.feed('x');
  if(console.feed('\\n')) return 30;
  uint8_t action[39]{}; action[0]=0xd0; action[24]=127; action[25]=action[34]=0x18;
  action[26]=action[35]=0xfe; action[27]=action[36]=0x34; action[32]=221; action[33]=5; action[37]=4;
  circle::SignalSample measured;
  if(!circle::espNowSignal(action,sizeof(action),-50,1,1,measured) || measured.rssi!=-50) return 31;
  action[37]=3; if(circle::espNowSignal(action,sizeof(action),-50,1,1,measured)) return 32;
  // Check the actual contour vertices through forward and reverse phase wraps.
  auto distance=[](circle::garden::ArtworkPoint a,circle::garden::ArtworkPoint b) {
    return hypotf(a.x-b.x,a.y-b.y);
  };
  for(int direction=0;direction<2;++direction) {
    circle::garden::State before;
    before.phase=direction?.00001f:.99999f;
    before.frequency=direction?.05f:4;
    before.mode=direction?circle::garden::Mode::Repel:circle::garden::Mode::Race;
    before.coupling=1;
    circle::garden::State after=before;
    circle::garden::SceneMotion motion; motion.reset(before);
    motion.rotation=direction?.000001f:.999999f;
    float rotation=motion.rotation;
    float advance=after.stepInfluence(.0001f,1);
    motion.step(.0001f,advance,after);
    for(uint8_t strand=0;strand<5;++strand)for(int i=0;i<=64;++i) {
      auto a=circle::garden::filamentPoint(before,strand,i*circle::garden::Tau/64,rotation);
      auto b=circle::garden::filamentPoint(after,strand,i*circle::garden::Tau/64,motion.rotation);
      if(distance(a,b)*103.2f>.5f) return 35;
    }
  }
  circle::garden::State shape;
  const float spreads[]={0.f,.19999f,.2f,.37f,.59999f,1.f};
  for(float spread: spreads) {
    shape.spread=spread;
    for(uint8_t strand=0;strand<5;++strand)
      if(distance(circle::garden::filamentPoint(shape,strand,0,.4f),
                  circle::garden::filamentPoint(shape,strand,circle::garden::Tau,.4f))>2e-5f) return 36;
  }
  for(int boundary=1;boundary<=4;++boundary)for(int i=0;i<=64;++i) {
    shape.spread=boundary*.2f-.00001f;
    auto a=circle::garden::filamentPoint(shape,2,i*circle::garden::Tau/64,.4f);
    shape.spread=boundary*.2f+.00001f;
    auto b=circle::garden::filamentPoint(shape,2,i*circle::garden::Tau/64,.4f);
    if(distance(a,b)>.001f) return 37;
  }
  circle::garden::SceneMotion slow,fast;
  shape.angle=.01f; slow.reset(shape); fast.reset(shape); shape.angle=.99f; shape.spread=1;
  for(int i=0;i<90;++i)slow.step(1.f/30,.7f/30,shape);
  for(int i=0;i<180;++i)fast.step(1.f/60,.7f/60,shape);
  if(fabsf(slow.rotation-fast.rotation)>1e-4f ||
     fabsf(slow.sample(shape).spread-fast.sample(shape).spread)>1e-4f ||
     fabsf(slow.sample(shape).angle-.99f)>1e-4f) return 38;
  circle::garden::SceneMotion angles;
  shape.angle=.99f; angles.reset(shape); shape.angle=.01f;
  angles.step(.02f,0,shape);
  float easedAngle=angles.sample(shape).angle;
  if(easedAngle<.99f && easedAngle>.01f) return 40;
  for(int i=0;i<200000;++i)slow.step(.04f,i%2?.53f:-.08f,shape);
  if(!isfinite(slow.rotation) || slow.rotation<0 || slow.rotation>=1) return 39;
  circle::gallery::Rhythm rhythm;
  rhythm.encode(out);for(int i=0;i<8;++i)std::printf("%02x",out[i]);std::puts("");
  circle::gallery::Weave weave;weave.hue=.25f;
  weave.encode(out);for(int i=0;i<7;++i)std::printf("%02x",out[i]);std::puts("");
  circle::gallery::TraceView goldenTrace;goldenTrace.channel=2;goldenTrace.scale=5;goldenTrace.live=false;
  goldenTrace.encode(out);for(int i=0;i<4;++i)std::printf("%02x",out[i]);std::puts("");
  circle::gallery::LoomControl goldenLoom;goldenLoom.hue=.25f;goldenLoom.touching=true;goldenLoom.reverse=true;goldenLoom.frozen=true;
  goldenLoom.encode(out);for(int i=0;i<10;++i)std::printf("%02x",out[i]);std::puts("");
  rhythm.rotate(-1);if(rhythm.rotation!=15 || !rhythm.hit(15)) return 41;
  rhythm.setLength(32);rhythm.pattern=0xffffffffUL;
  for(int i=0;i<32;++i)if(!rhythm.hit(i))return 42;
  rhythm.encode(out);out[1]=0;if(rhythm.decode(out,8))return 43;
  circle::gallery::Navigation nav;
  nav.update(true,0);nav.update(true,35);nav.update(false,100);nav.update(false,135);
  nav.update(true,200);nav.update(true,235);nav.update(false,300);
  if(nav.update(false,335)!=circle::gallery::Navigation::Menu || nav.update(false,900)!=circle::gallery::Navigation::None)return 44;
  nav.update(true,1000);nav.update(true,1035);nav.turn();nav.update(false,1100);
  if(nav.update(false,1135)!=circle::gallery::Navigation::None || nav.update(false,1600)!=circle::gallery::Navigation::None)return 45;
  circle::gallery::Applications apps;apps.begin(1);apps.gardenState.frequency=1.2f;
  if(!apps.activate(1))return 46;apps.rhythm.pattern=42;
  apps.activate(2);apps.weave.intensity=.8f;apps.activate(0);
  if(apps.gardenState.frequency!=1.2f || apps.rhythm.pattern!=42 || apps.weave.intensity!=.8f || apps.activate(circle::gallery::AppCount))return 47;
  circle::gallery::History history;circle::gallery::TraceSample traceSample;
  for(uint32_t i=0;i<700;++i) {traceSample.tick=i*100;history.append(traceSample);}
  if(history.count!=600 || history.ago(0)->tick!=69900 || history.ago(599)->tick!=10000 || history.ago(600))return 70;
  circle::gallery::TraceView microscope;microscope.scrub(20,history);microscope.mark(history);
  if(microscope.live || microscope.age(history)!=20 || !microscope.hasMark(history))return 71;
  uint32_t pinned=history.ago(microscope.age(history))->tick;
  history.append(traceSample);
  if(history.ago(microscope.age(history))->tick!=pinned)return 72;
  microscope.scrub(100000,history);if(microscope.age(history)!=599)return 73;
  microscope.scrub(-100000,history);if(microscope.age(history)!=0 || microscope.live)return 74;
  microscope.zoom(100);if(microscope.scale!=5)return 75;
  microscope.zoom(-100);if(microscope.scale!=0)return 76;
  for(int i=0;i<600;++i)history.append(traceSample);
  if(microscope.hasMark(history))return 77;
  history.newest=0xfffffffe;microscope.live=true;microscope.toggle(history);
  history.append(traceSample);history.append(traceSample);
  if(microscope.age(history)!=2)return 78;
  microscope.encode(out);circle::gallery::TraceView traceCopy;
  if(!traceCopy.decode(out,4) || traceCopy.decode(out,3))return 79;
  out[1]=5;if(traceCopy.decode(out,4))return 80;
  circle::gallery::Loom loom;loom.reset(42);loom.energy=1;loom.touching=true;loom.focusX=.3f;
  float peerX[15],peerY[15];for(int i=0;i<15;++i) {peerX[i]=cosf(i);peerY[i]=sinf(i);}
  for(int i=0;i<10000;++i)loom.tick(.04f,peerX,peerY,15);
  for(const auto& p:loom.particles)for(int j=0;j<loom.Trail;++j)if(!isfinite(p.x[j]) || !isfinite(p.y[j]) || p.x[j]*p.x[j]+p.y[j]*p.y[j]>.811f)return 81;
  float held=loom.particles[0].x[0];loom.frozen=true;loom.tick(.1f,peerX,peerY,15);
  if(loom.particles[0].x[0]!=held)return 82;
  loom.encode(out);circle::gallery::LoomControl loomCopy;
  if(!loomCopy.decode(out,10) || !loomCopy.frozen || fabsf(loomCopy.focusX-.3f)>.0001f)return 83;
  out[1]=8;if(loomCopy.decode(out,10))return 84;
  circle::TouchPoint seek;seek.down=true;seek.x=32768;seek.y=40000;
  microscope.live=true;microscope.scale=2;microscope.touch(seek,history);
  uint32_t sought=microscope.cursor;microscope.touch(seek,history);
  if(microscope.cursor!=sought)return 88;
  seek.down=false;microscope.touch(seek,history);seek.down=true;seek.y=10000;
  uint8_t channel=microscope.channel;microscope.touch(seek,history);microscope.touch(seek,history);
  if(microscope.channel!=(channel+1)%5)return 89;
  Canvas canvas;circle::gallery::Members noPeers;
  circle::gallery::renderTrace(canvas,microscope,history,1,true);
  circle::gallery::renderLoom(canvas,loom,noPeers,1,100,false);
  for(uint8_t i=0;i<circle::gallery::MenuCount;++i)circle::gallery::renderMenu(canvas,i);
  for(uint8_t i=0;i<circle::gallery::AppCount;++i)for(int page=0;page<3;++page)circle::gallery::renderHelp(canvas,i,page);
  if(canvas.texts<50 || canvas.lines<100)return 90;
  for(uint8_t i=0;i<circle::gallery::AppCount;++i) {
    if(circle::gallery::appIndex(circle::gallery::appId(i))!=i || !apps.activate(i))return 85;
    uint8_t count=apps.encode(out);if(count>24)return 86;
    circle::gallery::Members peers;circle::Header ah{circle::Kind::Hello,0,263,2,22,1,100};
    uint8_t mac[6]={2,0,0,0,0,2};auto* p=peers.hello(1,ah,mac,circle::gallery::appId(i),90,100);
    circle::View v{{circle::Kind::State,0,circle::gallery::appId(i),2,22,2,110},out,count};
    if(!p || !peers.snapshot(*p,v,110))return 87;
  }
  circle::gallery::Members galleryMembers;
  circle::Header admission{circle::Kind::Hello,0,263,2,22,1,100};uint8_t mac2[6]={2,0,0,0,0,2};
  auto* admitted=galleryMembers.hello(1,admission,mac2,258,90,100);
  if(!admitted || galleryMembers.leader(3,100)!=2)return 48;
  rhythm.length=16;rhythm.rotation=0;rhythm.encode(out);
  circle::View stateFrame{{circle::Kind::State,0,258,2,22,2,110},out,8};
  if(!galleryMembers.snapshot(*admitted,stateFrame,110) || galleryMembers.snapshot(*admitted,stateFrame,111))return 49;
  admission.tick=200;galleryMembers.hello(1,admission,mac2,258,190,200);
  stateFrame.header.sequence=3;stateFrame.header.tick=180;
  if(galleryMembers.snapshot(*admitted,stateFrame,201))return 50;
  admission.tick=150;if(galleryMembers.hello(1,admission,mac2,256,140,201))return 51;
  bool apply=false;
  if(!admitted->tempoAction(10,13000,apply) || !apply)return 52;
  if(!admitted->tempoAction(10,13000,apply) || apply || admitted->tempoAction(10,14000,apply) || admitted->tempoAction(9,12000,apply))return 53;
  circle::gallery::GroupClock follower,leader;leader.beat=123;leader.bpm=137;leader.encode(out);
  if(!follower.receive(out,9) || fabs(follower.beat-123)>.001)return 54;
  follower.beat=124;follower.receive(out,9);double previousBeat=follower.beat;
  for(int i=0;i<1000;++i) {follower.tick(40,false);if(follower.beat<=previousBeat)return 55;previousBeat=follower.beat;}
  circle::gallery::Sensors sensors;circle::RadioMaterial missing;
  for(int i=0;i<1000;++i)weave.tick(.04f,sensors,missing);
  if(!isfinite(weave.rotation) || weave.rotation<0 || weave.rotation>=1 || fabsf(weave.value-.5f)>.001f)return 56;
  rhythm.rotation=0;rhythm.pattern=0;rhythm.setLength(16);
  circle::TouchPoint top;top.down=true;top.x=32768;top.y=0;
  circle::TouchPoint right=top;right.x=65535;right.y=32768;
  rhythm.touch(top);rhythm.touch(right);rhythm.touch(top);
  if(!rhythm.hit(0) || !rhythm.hit(4))return 57;
  top.down=false;rhythm.touch(top);top.down=true;rhythm.touch(top);rhythm.touch(right);
  if(rhythm.hit(0) || rhythm.hit(4))return 58;
  rhythm.setLength(0);if(rhythm.length!=4)return 59;
  rhythm.pattern=1;rhythm.muted=true;
  if(!rhythm.hasBeat(0) || rhythm.hit(0))return 60;
  weave.frozen=true;float heldValue=weave.value,heldRotation=weave.rotation;
  sensors.turn(16);weave.source=circle::gallery::Weave::Motion;weave.tick(.1f,sensors,missing);
  if(weave.value!=heldValue || weave.rotation!=heldRotation)return 61;
  admission.tick=10;if(!galleryMembers.hello(1,admission,mac2,258,0,7000))return 62;
  circle::gallery::Members fullGallery;
  for(uint16_t id=2;id<=16;++id) {
    uint8_t mac[6]={2,0,0,0,0,uint8_t(id)};
    circle::Header h{circle::Kind::Hello,0,263,id,uint32_t(id),1,100};
    auto* p=fullGallery.hello(1,h,mac,circle::gallery::appId(id%3),90,100);
    if(!p || !p->tempoAction(10,12000,apply) || !apply)return 63;
  }
  circle::Header seventeenth{circle::Kind::Hello,0,263,17,17,1,100};
  if(fullGallery.count(100)!=15 || fullGallery.hello(1,seventeenth,other,256,90,100))return 64;
  if(fullGallery.count(6000)!=0)return 65;
  uint8_t metricMeta[]={METRICS_META};uint8_t metricChart[]={METRICS_CHART};
  circle::metrics::Lens lens;
  if(!lens.ingest(metricMeta,sizeof(metricMeta),0xfffffff0) || lens.ingest(metricMeta,sizeof(metricMeta),0xfffffff0))return 91;
  if(lens.slots[0].value!=12.5f || strcmp(lens.slots[0].label,"CPU") || lens.slots[0].stale(0x1000) || !lens.slots[0].stale(0x1400))return 92;
  for(auto byte:metricMeta)std::printf("%02x",byte);std::puts("");
  for(auto byte:metricChart)std::printf("%02x",byte);std::puts("");
  if(!lens.ingest(metricChart,sizeof(metricChart),0,true) || lens.slots[0].plotRevision)return 93;
  metricChart[11]=3;metricChart[12]=0;memset(metricChart+21,0,16);
  if(!lens.ingest(metricChart,sizeof(metricChart),0,true))return 94;
  metricChart[11]=1;if(!lens.ingest(metricChart,sizeof(metricChart),0,true) || lens.slots[0].plotRevision)return 95;
  metricChart[11]=2;if(!lens.ingest(metricChart,sizeof(metricChart),0,true) || lens.slots[0].plotRevision!=1 || lens.slots[0].mask[0]!=1)return 96;
  metricChart[21]=1;if(lens.ingest(metricChart,sizeof(metricChart),0,true))return 97;
  lens.hold();lens.tick(0x1400);if(!lens.view().stale(0))return 98;
  circle::write32(metricMeta+4,124);if(!lens.ingest(metricMeta,sizeof(metricMeta),10000) || lens.slots[0].plotRevision || lens.slots[0].stale(10000))return 99;
  metricMeta[2]=7;if(lens.ingest(metricMeta,sizeof(metricMeta),10000))return 100;
  if(lens.ingest(metricChart,sizeof(metricChart),10000,true))return 101;
  lens.turn(1,false);if(lens.held || lens.selected!=1)return 102;
  lens.touch(true);lens.touch(true);if(lens.window!=1)return 103;
  circle::metrics::render(canvas,lens,0xff00,12000);
  uint8_t dashboardPages[2][22]={DASHBOARD_PAGES};
  uint8_t dashboardMeta[6][41]={DASHBOARD_META};
  uint8_t dashboardCharts[4][4][37]={DASHBOARD_CHARTS};
  circle::metrics::Lens dashboard;
  if(!dashboard.configure(dashboardPages[1],22) || dashboard.pageCount)return 104;
  uint8_t corruptPage[22];memcpy(corruptPage,dashboardPages[1],22);corruptPage[10]=corruptPage[9];
  if(dashboard.configure(corruptPage,22) || !dashboard.configure(dashboardPages[0],22) || dashboard.pageCount!=2)return 105;
  if(!dashboard.configure(dashboardPages[0],22))return 106;
  memcpy(corruptPage,dashboardPages[0],22);corruptPage[12]='X';if(dashboard.configure(corruptPage,22))return 107;
  for(auto byte:dashboardPages[0])std::printf("%02x",byte);std::puts("");
  for(uint8_t i=0;i<6;++i)if(!dashboard.ingest(dashboardMeta[i],41,10000))return 108;
  for(uint8_t i=0;i<4;++i)if(!dashboard.ingest(dashboardCharts[0][i],37,10000,true))return 109;
  if(dashboard.plots[0].revision)return 110;
  for(uint8_t row=1;row<4;++row)for(uint8_t i=0;i<4;++i)if(!dashboard.ingest(dashboardCharts[row][i],37,10000,true))return 111;
  if(dashboard.plots[0].revision!=1 || dashboard.plots[1].revision!=1 || dashboard.plots[1].high[0]!=1050 || dashboard.plots[1].high[1]!=1050)return 112;
  Probe probe;circle::metrics::render(probe,dashboard,0xFD20,10000);
  if(!probe.fits() || !probe.contains("CPU BUSY ") || !probe.contains("MEM USED ") || !probe.contains("DISK USED "))return 113;
  dashboard.turn(1,false);if(dashboard.page!=1 || dashboard.selected!=3)return 114;
  circle::metrics::render(probe,dashboard,0xFD20,10000);
  if(!probe.fits() || !probe.contains("RX ") || !probe.contains("TX ") || !probe.contains("WIFI -38dBm"))return 115;
  auto setFloat=[](uint8_t* p,float v) {uint32_t bits;memcpy(&bits,&v,4);circle::write32(p,bits);};
  for(uint8_t row=2;row<4;++row) {
    uint8_t slot=row+1;circle::write32(dashboardMeta[slot]+8,2);setFloat(dashboardMeta[slot]+24,2100);
    if(!dashboard.ingest(dashboardMeta[slot],41,10100))return 116;
    for(uint8_t i=0;i<4;++i) {
      circle::write32(dashboardCharts[row][i]+6,2);setFloat(dashboardCharts[row][i]+17,2100);
      if(!dashboard.ingest(dashboardCharts[row][i],37,10100,true))return 117;
    }
    if(row==2 && (dashboard.plots[1].revision!=1 || dashboard.plots[1].high[0]!=1050))return 118;
  }
  if(dashboard.plots[1].revision!=2 || dashboard.plots[1].high[0]!=2100 || dashboard.plots[1].high[1]!=2100)return 119;
  dashboard.hold();setFloat(dashboardMeta[3]+16,1500);circle::write32(dashboardMeta[3]+8,3);
  if(!dashboard.ingest(dashboardMeta[3],41,10200) || dashboard.view(0).value!=1000 || dashboard.view(1).value!=250 || dashboard.heldPlot.revision!=2)return 120;
  dashboard.window=2;dashboard.tick(20000);
  circle::metrics::render(probe,dashboard,0xFD20,20000);
  if(!probe.fits() || !probe.contains("24h HELD OLD"))return 121;
  dashboard.hold();dashboard.gauge=true;dashboard.window=0;
  dashboard.slots[3].value=3.4e38f;dashboard.slots[4].value=9e15f;
  circle::metrics::render(probe,dashboard,0xFD20,20000);
  if(!probe.fits() || !probe.contains("WIFI STALE"))return 122;
  dashboard.slots[5].flags=0;circle::metrics::render(probe,dashboard,0xFD20,20000);
  if(!probe.fits() || !probe.contains("WIFI N/A"))return 125;
  uint8_t badUnit[41];memcpy(badUnit,dashboardMeta[3],41);badUnit[38]='%';badUnit[39]=badUnit[40]=0;circle::write32(badUnit+8,4);
  if(dashboard.ingest(badUnit,41,20000))return 123;
  dashboard.selectPage(0);circle::metrics::render(probe,dashboard,0xFD20,20000);
  if(!probe.fits())return 124;
  bikeChecks();
  return 0;
}
""")
    source.write_text(
        source.read_text()
        .replace("METRICS_META", ",".join(str(v) for v in metric_meta))
        .replace("METRICS_CHART", ",".join(str(v) for v in metric_charts[0]))
        .replace(
            "DASHBOARD_PAGES",
            ",".join("{" + ",".join(str(v) for v in p) + "}" for p in dashboard_pages),
        )
        .replace(
            "DASHBOARD_META",
            ",".join("{" + ",".join(str(v) for v in p) + "}" for p in dashboard_meta),
        )
        .replace(
            "DASHBOARD_CHARTS",
            ",".join(
                "{" + ",".join("{" + ",".join(str(v) for v in p) + "}" for p in charts) + "}"
                for charts in dashboard_charts
            ),
        )
    )
    binary = artifact / "check"
    run(
        root,
        [
            compiler,
            "-std=c++11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-I",
            str(root / "firmware" / "libraries" / "CircleRuntime" / "src"),
            "-I",
            str(root / "tests"),
            str(source),
            "-o",
            str(binary),
        ],
    )
    actual = run(root, [str(binary)]).strip()
    wire_hex = (
        Frame(Kind.STATE, 256, 1, 0x01020304, 65535, 0xFFFFFFFE, b"\0\1\0\xff").encode().hex()
    )
    garden = Garden(42, 0.25, 0.75, 0.35, 1)
    expected = wire_hex + "\n" + garden.payload().hex() + "\n" + garden.legacy_payload().hex()
    expected += "\n0110000011110000\n01000080004000"
    expected += "\n" + TraceView(2, 5, True).encode().hex()
    expected += "\n" + LoomControl(touching=True, reverse=True, frozen=True).encode().hex()
    expected += "\n" + metric_meta.hex() + "\n" + metric_charts[0].hex()
    expected += "\n" + dashboard_pages[0].hex()
    bike_wire = Frame(
        Kind.STATE, 268, 2, 17, 65535, 0xFFFFFFF0, struct.pack("<BIIHH", 1, 2, 1000, 50, 1000)
    ).encode()
    expected += "\n" + bike_wire.hex()
    if actual != expected:
        raise RuntimeError(f"Firmware/host wire mismatch: {actual} != {expected}")
    write_json(
        artifact / "conformance.json",
        {
            "status": "passed",
            "wire_hex": wire_hex,
            "garden_state_hex": expected.splitlines()[1],
            "bike_state_hex": bike_wire.hex(),
            "implementations": ["Python", "C++11"],
            "animation_checks": [
                "Contour vertices move less than half a logical pixel across forward and reverse phase wraps",
                "Contours close at every tested fractional shape setting",
                "Lobe-count boundaries interpolate continuously",
                "Presentation easing agrees at 30 and 60 Hz; angles take the short path",
                "Rotation stays finite and bounded through 200000 updates",
            ],
            "gallery_checks": [
                "Rhythm and Weave golden codecs",
                "Double-click and clutch suppression",
                "Application state isolation",
                "Visit and discovery reorder rejection",
                "Tempo action idempotency and conflict rejection",
                "Monotonic clock correction",
                "Bounded sensor-driven animation with neutral missing data",
                "600-sample ring rollover, anchored scrub, bookmark expiry and counter wrap",
                "Touch seeking does not accumulate while held; sensor tap changes once per contact",
                "Loom remains finite within its boundary under 15 concurrent peer attractors",
                "Frozen Loom preserves particle positions; isolated codecs for all six apps",
                "All new renderers, menu cards and help pages execute in native C++",
                "Host/firmware Metrics Lens presentation and chart packets match",
                "Chart chunks reorder and commit atomically; conflicts, old revisions and mixed epochs rejected",
                "Stale/held values expire across uptime wrap and cannot revive after expiry",
            ],
        },
    )
    return artifact
