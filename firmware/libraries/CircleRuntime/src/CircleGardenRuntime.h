#pragma once
#include "CircleInstallationRender.h"
#include "CircleGardenSettings.h"
#include "CircleConsole.h"
#include "CircleEspNow.h"
#include <WiFi.h>
#include <Preferences.h>

namespace circle {
namespace garden {
// An installation group uses broadcast replaceable snapshots. Discovery is not authentication.
class Runtime {
public:
  State state;
  Group group;
  Particles particles;
  SceneMotion motion;
  PressGesture button;
  DialMotion dial;
  RadioMaterial material;
  Timing renderTiming,inputTiming;
  uint16_t node;
  uint32_t groupId=DefaultGroup,session=0,received=0,frames=0,touches=0,offlineUntil=0;
  uint32_t csiSamples=0;
  float csiEnergy=0,csiVariation=0,brightness=.12f;
  bool enabled=true,radioReady=false,settingsLoaded=false,csiEnabled=false;
  int32_t detents=0;
  explicit Runtime(uint16_t id):node(id) {}

  void begin() {
    state.seed=node*7919; state.frequency=node==1?.7f:.85f; state.phase=node==1?0:.45f;
    state.hue=node==1?.08f:.52f;
    Preferences identity;
    if(identity.begin("circle-node-v1",true)) {
      uint16_t saved=identity.getUShort("id",node);
      if(saved && saved!=65535) node=saved;
      groupId=identity.getUInt("group",DefaultGroup); identity.end();
    }
    state.seed=node*7919;
    state.hue=fmodf(.08f+(node-1)*.4142f,1.f);
    loadSettings();
    session=esp_random(); if(!session)session=1;
    uint8_t channel=1; bool lr=true;
    Preferences settings;
    if(settings.begin("pg-radio-v1",true)) {
      channel=settings.getUChar("channel",1); lr=settings.getBool("lr",true); settings.end();
    }
    if(channel!=1 && channel!=6 && channel!=11)channel=1;
    radioReady=radio().begin(channel) && radio().configure(channel,lr) && radio().addPeer(broadcast_);
    lastStep_=millis(); physicsAt_=lastStep_; nextSend_=lastStep_+(node*7)%50;
    particles.reset(state.seed);
    motion.reset(state);
  }
  bool online(uint32_t now) const { return enabled && (!offlineUntil || int32_t(now-offlineUntil)>=0); }
  bool linked(uint32_t now) const { return online(now) && group.freshCount(now)>0; }
  void rotate(int steps) {
    if(!steps)return;
    detents+=steps;
    if(button.held) {
      button.clutch();
      if(state.mode==Mode::Gravity)state.rotate(steps);
      else state.coupling=unit(state.coupling+steps*.025f);
    } else {
      int accelerated=dial.accelerate(steps,millis());
      if(state.mode==Mode::Gravity)state.coupling=unit(state.coupling+accelerated*.025f);
      else state.rotate(accelerated);
      state.momentum=fmaxf(-2,fminf(2,state.momentum+accelerated*.035f));
    }
  }
  void press(bool down,uint32_t now) {
    auto event=button.update(down,now); state.pressed=button.held;
    if(event==PressGesture::Short)state.mode=Mode((uint8_t(state.mode)+1)%5);
    if(event==PressGesture::Long && state.mode!=Mode::Gravity)enabled=!enabled;
  }
  void touchInput(const TouchPoint& point,uint32_t now) {
    if(inputAt_)inputTiming.add(uint32_t(now-inputAt_)*1000);
    inputAt_=now;
    if(point.down && !state.touching)++touches;
    state.touch(point.x,point.y,point.down);
  }
  void touch() { state.pulse=1; ++touches; }
  template<class Canvas> void render(Canvas& canvas,int size) {
    renderInstallation(canvas,size,state,group,node,particles,material,enabled,button.held,millis(),motion,button.clutched);
  }
  float ambient() const {
    return brightness*fminf(1.f,.2f+.35f*(1+sinf(state.phase*Tau))+.4f*state.pulse);
  }
  float ambientPhase() const {return state.phase;}

  void tick(uint32_t now) {
    applyPendingRadio();
    RadioPacket packet;
    for(uint8_t budget=0;budget<32 && radio().receive(packet);++budget) {
      if(!online(now))continue;
      View view{};
      if(!decode(packet.data,packet.size,view) || view.header.app!=App || view.header.flags) { ++group.rejected; continue; }
      if(view.header.kind==Kind::Hello) {
        if(view.size!=11 || memcmp(view.payload,"GRDN",4) || view.payload[4]!=2 || read32(view.payload+5)!=groupId) { ++group.rejected; continue; }
        group.hello(node,view.header.sender,packet.mac,view.header.session,now);
      } else if(view.header.kind==Kind::State) {
        if(group.snapshot(view.header.sender,packet.mac,view.header.session,view.header.sequence,view.payload,view.size,now))++received;
      }
    }
    SignalSample sample;
    for(uint8_t budget=0;budget<64 && radio().receiveSignal(sample);++budget) {
      Peer* peer=group.byMac(sample.mac);
      if(peer) { peer->signal.sample(sample.rssi,sample.tick); material.sample(sample.rssi,sample.tick); }
    }
    CsiSample csi;
    for(uint8_t budget=0;budget<4 && radio().receiveCsi(csi);++budget) {
      if(!group.byMac(csi.mac) || !csi.size)continue;
      float energy=0; for(uint16_t i=0;i<csi.size;++i)energy+=abs(int(csi.data[i]));
      energy/=csi.size;
      if(csiSamples)csiVariation=.9f*csiVariation+.1f*fabsf(energy-csiEnergy);
      csiEnergy=energy; ++csiSamples;
    }
    if(radioReady && online(now) && !radio().busy()) {
      if(uint32_t(now-lastHello_)>=1000+(node*17)%200) {
        uint8_t hello[11]={'G','R','D','N',2}; write32(hello+5,groupId); write16(hello+9,width_);
        transmit(Kind::Hello,hello,sizeof(hello),now); lastHello_=now;
      } else if(int32_t(now-nextSend_)>=0) {
        uint8_t data[24]; state.encode(data); transmit(Kind::State,data,sizeof(data),now);
        uint32_t interval=snapshotInterval(now);
        if(uint32_t(now-nextSend_)>interval*2)nextSend_=now;
        nextSend_+=int(interval)+int(esp_random()%7)-3;
      }
    }
    float dt=fminf(.1f,uint32_t(now-lastStep_)*.001f);
    material.tick(now,dt);
    for(auto& peer:group.peers)if(peer.id) {
      peer.signal.minimum=material.minimum; peer.signal.maximum=material.maximum;
      peer.signal.calibrated=material.calibrated; peer.signal.tick(now,dt);
    }
    state.field=material.strength;
    float advance=state.stepInfluence(dt,online(now)?group.influence(state,now):0);
    motion.step(dt,advance,state); lastStep_=now;
    if(state.mode==Mode::Gravity && uint32_t(now-physicsAt_)>=8) {
      Attractor wells[MaxPeers+1]; uint8_t count=0; wells[count++]=attractor(state,node);
      for(const auto& peer:group.peers)if(online(now) && peer.fresh(now))wells[count++]=attractor(peer.state,peer.id);
      particles.step(uint32_t(now-physicsAt_)*.001f,wells,count,state.frequency);
      physicsAt_=now;
    } else if(state.mode!=Mode::Gravity)physicsAt_=now;
    if(uint32_t(now-stressAt_)>=1000) {
      uint32_t total=radio().completed(),failed=radio().linkFailures();
      float fraction=total==completed_?0:float(failed-failed_)/float(total-completed_);
      material.stress=.7f*material.stress+.3f*fraction;
      completed_=total; failed_=failed; stressAt_=now;
    }
    for(uint8_t budget=0;budget<64 && Serial.available();++budget)
      if(console_.feed(Serial.read()))handleConsole();
    if(restartAt_ && int32_t(now-restartAt_)>=0)ESP.restart();
  }

  void report(int size,bool touchReady) {
    width_=size;
    uint32_t now=millis(),elapsed=now-lastReport_;
    if(elapsed<reportInterval_)return;
    if(uint32_t(now-fpsAt_)>=1000) {
      fps_=(frames-lastFrames_)*1000.f/uint32_t(now-fpsAt_); lastFrames_=frames; fpsAt_=now;
    }
    float fps=fps_;
    if(reportInterval_==50 && elapsed<200)lastReport_+=50; else lastReport_=now;
    if(Serial.availableForWrite()<3000)return;
    Serial.printf("{\"project\":\"phase-garden\",\"version\":\"0.3.2\",\"node\":%u,\"width\":%d,\"uptime_ms\":%lu,\"session\":%lu,\"mac\":\"%s\",\"group_id\":%lu,\"state_schema\":2,",node,size,(unsigned long)now,(unsigned long)session,WiFi.macAddress().c_str(),(unsigned long)groupId);
    Serial.printf("\"radio_ready\":%s,\"touch_ready\":%s,\"paired\":%s,\"online\":%s,\"enabled\":%s,\"peers\":%u,\"conflicts\":%lu,",truth(radioReady),truth(touchReady),truth(linked(now)),truth(online(now)),truth(enabled),group.freshCount(now),(unsigned long)group.conflicts);
    Serial.printf("\"frames\":%lu,\"fps\":%.1f,\"render_p95_us\":%lu,\"render_max_us\":%lu,\"input_p95_us\":%lu,\"input_max_us\":%lu,",(unsigned long)frames,double(fps),(unsigned long)renderTiming.p95(),(unsigned long)renderTiming.maximum,(unsigned long)inputTiming.p95(),(unsigned long)inputTiming.maximum);
    Serial.printf("\"mode\":\"%s\",\"phase\":%.5f,\"frequency_hz\":%.3f,\"coupling\":%.3f,\"pulse\":%.3f,\"spread\":%.3f,\"angle\":%.3f,\"hue\":%.3f,\"momentum\":%.3f,\"field\":%.3f,\"touching\":%s,\"pressed\":%s,",modeName(state.mode),double(state.phase),double(state.frequency),double(state.coupling),double(state.pulse),double(state.spread),double(state.angle),double(state.hue),double(state.momentum),double(state.field),truth(state.touching),truth(state.pressed));
    Serial.printf("\"detents\":%ld,\"touches\":%lu,\"received\":%lu,\"rejected\":%lu,\"radio_drops\":%lu,\"signal_drops\":%lu,\"link_failures\":%lu,\"tx_completed\":%lu,",long(detents),(unsigned long)touches,(unsigned long)received,(unsigned long)group.rejected,(unsigned long)radio().drops(),(unsigned long)radio().signalDrops(),(unsigned long)radio().linkFailures(),(unsigned long)radio().completed());
    Serial.printf("\"signal_ready\":%s,\"rssi_valid\":%s,\"rssi_dbm\":",truth(radio().signalReady()),truth(material.fresh));
    if(material.fresh)Serial.printf("%.1f",double(material.smoothed)); else Serial.print("null");
    Serial.printf(",\"rssi_samples\":%lu,\"calibrating\":%s,\"calibration_accepted\":%s,\"calibration_samples\":%lu,\"rssi_low\":%d,\"rssi_high\":%d,\"csi_enabled\":%s,\"csi_samples\":%lu,\"csi_energy\":%.3f,\"csi_variation\":%.3f,\"csi_drops\":%lu,",(unsigned long)material.samples,truth(material.calibrating),truth(material.calibrationAccepted),(unsigned long)material.calibrationSamples,int(material.minimum),int(material.maximum),truth(csiEnabled),(unsigned long)csiSamples,double(csiEnergy),double(csiVariation),(unsigned long)radio().csiDrops());
    Serial.printf("\"brightness\":%.3f,\"settings_loaded\":%s,\"channel\":%u,\"long_range\":%s,\"ofdm\":%s,\"heap\":%u,\"min_heap\":%u,\"snapshot_interval_ms\":%u,\"calibrated\":%s,\"rssi_baseline_dbm\":%.1f,\"members\":[",double(brightness),truth(settingsLoaded),radio().channel(),truth(radio().longRange()),truth(radio().ofdm()),ESP.getFreeHeap(),ESP.getMinFreeHeap(),snapshotInterval(now),truth(material.calibrated),double(material.baseline));
    bool comma=false;
    for(const auto& peer:group.peers)if(peer.id) {
      if(comma)Serial.print(','); comma=true;
      Serial.printf("{\"id\":%u,\"age_ms\":%lu,\"fresh\":%s,\"phase\":",peer.id,(unsigned long)(peer.hasState?uint32_t(now-peer.lastState):0xffffffffUL),truth(peer.fresh(now)));
      if(peer.hasState)Serial.printf("%.3f",double(peer.state.phase)); else Serial.print("null");
      Serial.print(",\"rssi_dbm\":");
      if(peer.signal.fresh)Serial.printf("%.1f",double(peer.signal.smoothed)); else Serial.print("null");
      Serial.print('}');
    }
    Serial.println("]}");
  }
private:
  static const char* truth(bool value) { return value?"true":"false"; }
  EspNowTransport& radio() { return EspNowTransport::instance(); }
  Console console_;
  Console::Request pendingRequest_;
  uint16_t sequence_=0,width_=240;
  uint32_t lastStep_=0,lastHello_=0,nextSend_=0,lastReport_=0,lastFrames_=0,inputAt_=0,physicsAt_=0;
  uint32_t stressAt_=0,completed_=0,failed_=0,restartAt_=0;
  uint32_t reportInterval_=1000;
  uint32_t fpsAt_=0; float fps_=0;
  uint8_t requestedChannel_=0;
  bool requestedLR_=false,requestedOfdm_=false;
  const uint8_t broadcast_[6]={255,255,255,255,255,255};
  void transmit(Kind kind,const uint8_t* payload,uint16_t size,uint32_t now) {
    uint8_t data[MaxFrame]; Header h{kind,0,App,node,session,sequence_++,now};
    size_t length=circle::encode(h,payload,size,data,sizeof(data)); radio().send(broadcast_,data,length);
  }
  uint16_t snapshotInterval(uint32_t now) {
    uint16_t interval=(1000U*(group.activeCount(now)+1)+119)/120;
    return radio().longRange() && interval>50?interval:50;
  }
  bool loadSettings() {
    return loadNamespace("pg-state-v3") || loadNamespace("pg-state-v2");
  }
  bool loadNamespace(const char* space) {
    Preferences settings; if(!settings.begin(space,true))return false;
    uint8_t data[SettingsSize]; size_t size=settings.getBytes("preset",data,sizeof(data)); settings.end();
    float phase=state.phase;
    bool ok=decodeSettings(data,size,state,enabled,brightness,material.minimum,material.maximum,&material.calibrated);
    if(ok) { state.phase=phase; settingsLoaded=true; }
    return ok;
  }
  bool saveSettings() {
    uint8_t data[SettingsSize]; encodeSettings(state,enabled,brightness,material.minimum,material.maximum,data,material.calibrated);
    Preferences settings; if(!settings.begin("pg-state-v3",false))return false;
    bool ok=settings.putBytes("preset",data,sizeof(data))==sizeof(data); settings.end(); return ok;
  }
  void reply(const Console::Request& request,bool ok,const char* status) {
    if(Serial.availableForWrite()<256)return;
    Serial.printf("{\"type\":\"reply\",\"node\":%u,\"session\":%lu,\"request_id\":%lu,\"ok\":%s,\"status\":\"%s\"}\n",node,(unsigned long)session,(unsigned long)request.id,truth(ok),status);
  }
  void applyPendingRadio() {
    if(!requestedChannel_ || radio().busy())return;
    bool ok=radio().configure(requestedChannel_,requestedLR_,requestedOfdm_);
    if(ok && !requestedOfdm_) {
      Preferences settings;
      ok=settings.begin("pg-radio-v1",false);
      if(ok) {
        ok=settings.putUChar("channel",requestedChannel_)==1 && settings.putBool("lr",requestedLR_)==1;
        settings.end();
      }
    }
    requestedChannel_=0; radioReady=ok;
    console_.remember(pendingRequest_,ok); reply(pendingRequest_,ok,ok?"applied":"radio_failed");
  }
  static bool number(const char* text,float& value,float low,float high) {
    char* end=nullptr; errno=0; value=strtof(text,&end);
    return !errno && end!=text && !*end && isfinite(value) && value>=low && value<=high;
  }
  enum Result { Rejected,Applied,Queued };
  Result apply(const char* text) {
    if(!strcmp(text,"pulse")) { touch(); return Applied; }
    if(!strcmp(text,"offline 5000")) { offlineUntil=millis()+5000; return Applied; }
    if(!strcmp(text,"turn 4")) { rotate(4); return Applied; }
    if(!strcmp(text,"state"))return Applied;
    if(!strcmp(text,"record on")) { reportInterval_=50; return Applied; }
    if(!strcmp(text,"record off")) { reportInterval_=1000; return Applied; }
    if(!strcmp(text,"restart")) { restartAt_=millis()+250; return Applied; }
    if(!strcmp(text,"save"))return saveSettings()?Applied:Rejected;
    if(!strcmp(text,"load"))return loadSettings()?Applied:Rejected;
    if(!strcmp(text,"network on")) { enabled=true; return Applied; }
    if(!strcmp(text,"network off")) { enabled=false; return Applied; }
    if(!strcmp(text,"calibrate")) { material.calibrate(millis()); return Applied; }
    if(!strcmp(text,"csi on") || !strcmp(text,"csi off")) {
      bool on=!strcmp(text,"csi on"); if(!radio().setCsi(on))return Rejected;
      csiEnabled=on; return Applied;
    }
    const char* modes[]={"race","duet","repel","field","gravity"};
    for(uint8_t i=0;i<5;++i) {
      if(!strncmp(text,"mode ",5) && !strcmp(text+5,modes[i])) { state.mode=Mode(i); return Applied; }
    }
    if(!strncmp(text,"preset ",7)) {
      const char* name=text+7;
      bool quiet=!strcmp(name,"quiet"),garden=!strcmp(name,"garden"); int selected=-1;
      for(uint8_t i=0;i<5;++i)if(!strcmp(name,modes[i]))selected=i;
      if(!quiet && !garden && selected<0)return Rejected;
      state.mode=selected<0?Mode::Duet:Mode(selected); state.frequency=quiet?.25f:node==1?.7f:.85f;
      state.coupling=quiet?.12f:.35f; state.angle=.25f; state.spread=.5f; state.hue=node==1?.08f:.52f;
      state.momentum=0; state.pulse=0; brightness=quiet?.03f:.12f; enabled=true; particles.reset(state.seed);
      return Applied;
    }
    float value=0;
    if(!strncmp(text,"frequency ",10) && number(text+10,value,.05f,4)) { state.frequency=value; return Applied; }
    if(!strncmp(text,"coupling ",9) && number(text+9,value,0,1)) { state.coupling=value; return Applied; }
    if(!strncmp(text,"hue ",4) && number(text+4,value,0,1)) { state.hue=value; return Applied; }
    if(!strncmp(text,"brightness ",11) && number(text+11,value,0,.3f)) { brightness=value; return Applied; }
    if(!strncmp(text,"identity ",9) && number(text+9,value,1,65534) && floorf(value)==value) {
      Preferences settings; if(!settings.begin("circle-node-v1",false))return Rejected;
      bool ok=settings.putUShort("id",uint16_t(value))==2; settings.end();
      if(ok)restartAt_=millis()+250; return ok?Applied:Rejected;
    }
    if(!strncmp(text,"group ",6)) {
      char* end=nullptr; errno=0; unsigned long value=strtoul(text+6,&end,10);
      if(errno || end==text+6 || *end || text[6]=='-' || value>0xffffffffUL)return Rejected;
      Preferences settings; if(!settings.begin("circle-node-v1",false))return Rejected;
      bool ok=settings.putUInt("group",uint32_t(value))==4; settings.end();
      if(ok)restartAt_=millis()+250; return ok?Applied:Rejected;
    }
    const uint8_t channels[]={1,6,11};
    for(uint8_t channel:channels) {
      char command[32];
      for(uint8_t mode=0;mode<3;++mode) {
        snprintf(command,sizeof(command),"radio %u %s",channel,mode==0?"standard":mode==1?"lr":"csi");
        if(!strcmp(text,command)) {
          requestedChannel_=channel; requestedLR_=mode==1; requestedOfdm_=mode==2; return Queued;
        }
      }
    }
    return Rejected;
  }
  void handleConsole() {
    Console::Request request;
    if(!console_.request(request))return;
    if(request.id && request.session!=session) { reply(request,false,"session_changed"); return; }
    int prior=console_.prior(request);
    if(prior) { reply(request,prior==1,prior==-2?"id_conflict":"duplicate"); return; }
    if(requestedChannel_) {
      if(request.id!=pendingRequest_.id || request.hash!=pendingRequest_.hash)reply(request,false,"busy");
      return;
    }
    Result result=apply(request.command);
    if(result==Queued) { pendingRequest_=request; return; }
    console_.remember(request,result==Applied); reply(request,result==Applied,result==Applied?"applied":"invalid_command");
  }
};
} // namespace garden
} // namespace circle
