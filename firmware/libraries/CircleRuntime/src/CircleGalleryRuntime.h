#pragma once
#include "CircleGalleryRender.h"
#include "CircleGardenSettings.h"
#include "CircleConsole.h"
#include "CircleEspNow.h"
#include <Preferences.h>
#include <WiFi.h>

namespace circle {
namespace gallery {
class Runtime {
public:
  Applications apps;Members members;Sensors sensors;GroupClock clock;Navigation navigation;
  RadioMaterial material;Timing renderTiming,inputTiming;
  uint16_t node;uint32_t session=0,groupId=garden::DefaultGroup,frames=0,received=0;
  float brightness=.12f;bool enabled=true,radioReady=false;
  int menu=-1,help=-1;bool sensorPage=false;
  explicit Runtime(uint16_t id):node(id) {}
  void begin() {
    Preferences p;
    if(p.begin("circle-node-v1",true)) {node=p.getUShort("id",node);groupId=p.getUInt("group",groupId);p.end();}
    if(!node || node==65535)node=1;
    session=esp_random();if(!session)session=1;
    apps.begin(node);
    for(uint8_t i=0;i<AppCount;++i)loadApp(i);apps.motion.reset(apps.gardenState);
    if(p.begin("cg-shell-v1",true)) {
      uint8_t selected=p.getUChar("app",0);apps.active=selected<AppCount?selected:0;
      brightness=fminf(.3f,fmaxf(0,p.getFloat("brightness",.12f)));enabled=p.getBool("enabled",true);
      clock.bpm=fminf(240,fmaxf(40,p.getFloat("tempo",120)));p.end();
    }
    uint8_t channel=1;bool lr=true;
    if(p.begin("cg-radio-v1",true)) {channel=p.getUChar("channel",1);lr=p.getBool("lr",true);txPower_=p.getUChar("power",78);p.end();}
    if(channel!=1 && channel!=6 && channel!=11)channel=1;
    radioReady=radio().begin(channel) && radio().configure(channel,lr) && radio().addPeer(broadcast_);
    if(txPower_<8 || txPower_>78)txPower_=78;
    radioReady=radioReady && esp_wifi_set_max_tx_power(txPower_)==ESP_OK;
    tickAt_=millis();visit_=tickAt_;helloAt_=tickAt_-2000;stateAt_=tickAt_;
    desiredTempo_=clock.bpm;requestCounter_=esp_random();startupUntil_=tickAt_+2400;
  }
  void rotate(int steps) {
    if(!steps)return;
    sensors.turn(steps);navigation.turn();
    if(menu>=0) {menu=(menu+steps%MenuCount+MenuCount)%MenuCount;return;}
    if(help>=0) {help=(help+steps%3+3)%3;return;}
    if(sensorPage)return;
    bool held=navigation.button.held;
    if(apps.active==0) {
      if(!held) {
        steps=gardenDial_.accelerate(steps,millis());
        apps.gardenState.momentum=fmaxf(-2,fminf(2,apps.gardenState.momentum+steps*.035f));
      }
      if(held) {
        if(apps.gardenState.mode==garden::Mode::Gravity)apps.gardenState.rotate(steps);
        else apps.gardenState.coupling=unit(apps.gardenState.coupling+steps*.025f);
      } else if(apps.gardenState.mode==garden::Mode::Gravity)apps.gardenState.coupling=unit(apps.gardenState.coupling+steps*.025f);
      else apps.gardenState.rotate(steps);
    } else if(apps.active==1) {
      if(held)setTempo((tempoPending_||tempoDirty_?desiredTempo_:clock.bpm)+steps);
      else apps.rhythm.rotate(steps);
    } else if(apps.active==2) {
      if(held) {apps.weave.hue+=steps*.025f;apps.weave.hue-=floorf(apps.weave.hue);}
      else apps.weave.intensity=unit(apps.weave.intensity+steps*.025f);
    } else if(apps.active==4) {
      if(held) {apps.loom.hue+=steps*.025f;apps.loom.hue-=floorf(apps.loom.hue);}
      else apps.loom.energy=unit(apps.loom.energy+steps*.025f);
    } else if(apps.active==6)apps.metricsLens.turn(steps,held);
    else {
      TraceView& view=apps.active==3?apps.microscope:apps.observatory;
      if(held)view.zoom(steps);
      else if(apps.active==3)view.scrub(steps,apps.history);
      else view.channel=(int(view.channel)+steps%5+5)%5;
    }
  }
  void press(bool down,uint32_t now) {
    auto event=navigation.update(down,now);
    apps.gardenState.pressed=apps.active==0 && menu<0 && help<0 && !sensorPage && navigation.button.held;
    if(event==Navigation::Menu) {menu=menu<0?apps.active:-1;help=-1;sensorPage=false;clearInput();return;}
    if(event==Navigation::Click) {
      if(menu>=0) {
        int selected=menu;menu=-1;
        if(selected<AppCount)select(selected,now);
        else if(selected==AppCount)help=0;
        else if(selected==AppCount+1)sensorPage=true;
        else if(selected==AppCount+2)save();
        clearInput();return;
      }
      if(help>=0 || sensorPage) {help=-1;sensorPage=false;clearInput();return;}
      if(apps.active==0)apps.gardenState.mode=garden::Mode((uint8_t(apps.gardenState.mode)+1)%5);
      else if(apps.active==1)apps.rhythm.muted=!apps.rhythm.muted;
      else if(apps.active==2)apps.weave.source=Weave::Source((apps.weave.source+1)%3);
      else if(apps.active==3)apps.microscope.toggle(apps.history);
      else if(apps.active==4)apps.loom.reverse=!apps.loom.reverse;
      else if(apps.active==5)apps.observatory.toggle(apps.history);
      else apps.metricsLens.gauge=!apps.metricsLens.gauge;
    } else if(event==Navigation::Long && menu<0 && help<0 && !sensorPage) {
      if(apps.active==0 && apps.gardenState.mode!=garden::Mode::Gravity)enabled=!enabled;
      else if(apps.active==1)apps.rhythm.setLength(apps.rhythm.length==32?8:apps.rhythm.length+4);
      else if(apps.active==2)apps.weave.frozen=!apps.weave.frozen;
      else if(apps.active==3)apps.microscope.mark(apps.history);
      else if(apps.active==4)apps.loom.frozen=!apps.loom.frozen;
      else if(apps.active==5)apps.observatory.live=true;
      else if(apps.active==6)apps.metricsLens.hold();
    }
  }
  void touchInput(const TouchPoint& point,uint32_t now) {
    if(inputAt_)inputTiming.add(uint32_t(now-inputAt_)*1000);inputAt_=now;
    sensors.touch=point;
    if(!point.down)touchBlocked_=false;
    if(touchBlocked_ || menu>=0 || help>=0 || sensorPage)return;
    if(apps.active==0)apps.gardenState.touch(point.x,point.y,point.down);
    else if(apps.active==1)apps.rhythm.touch(point);
    else if(apps.active==3)apps.microscope.touch(point,apps.history);
    else if(apps.active==6)apps.metricsLens.touch(point.down);
  }
  void select(uint8_t index,uint32_t now) {
    if(index>=AppCount)return;
    apps.activate(index);visit_=now;helloAt_=now-2000;stateAt_=now;
    menu=-1;help=-1;sensorPage=false;clearInput();
    Preferences p;if(p.begin("cg-shell-v1",false)) {p.putUChar("app",index);p.end();}
  }
  void tick(uint32_t now) {
    if(requestedPower_ && !radio().busy()) {
      if(esp_wifi_set_max_tx_power(requestedPower_)==ESP_OK) {
        txPower_=requestedPower_;Preferences p;if(p.begin("cg-radio-v1",false)) {p.putUChar("power",txPower_);p.end();}
      }
      requestedPower_=0;
    }
    if(requestedChannel_ && !radio().busy()) {
      radioReady=radio().configure(requestedChannel_,requestedLR_);
      if(radioReady) {Preferences p;if(p.begin("cg-radio-v1",false)) {p.putUChar("channel",requestedChannel_);p.putBool("lr",requestedLR_);p.end();}}
      requestedChannel_=0;helloAt_=now-2000;
    }
    uint32_t elapsed=uint32_t(now-tickAt_);float dt=fminf(.1f,elapsed*.001f);tickAt_=now;
    // Renew the admission epoch without resetting models, before signed tick comparisons age out.
    if(uint32_t(now-visit_)>=86400000UL) {visit_=now;helloAt_=now-2000;}
    if(enabled)receive(now);
    else {RadioPacket discard;for(uint8_t n=0;n<32 && radio().receive(discard);++n){}}
    SignalSample signal;
    for(uint8_t n=0;n<64 && radio().receiveSignal(signal);++n) {
      auto* peer=members.find(signal.mac);
      if(enabled && peer && peer->present(now)) {peer->signal.sample(signal.rssi,signal.tick);material.sample(signal.rssi,signal.tick);}
    }
    material.tick(now,dt);sensors.tick(dt);
    apps.metricsLens.tick(now);
    for(auto& p:members.items)if(p.id) {
      p.signal.tick(now,dt);
      auto* gp=apps.gardenPeers.byMac(p.mac);if(gp)gp->signal=p.signal;
    }
    leader_=enabled?members.leader(node,now):node;
    clock.tick(elapsed,leader_==node);
    if(leader_==node && tempoDirty_) {clock.bpm=desiredTempo_;tempoDirty_=false;tempoPending_=false;}
    Sensors routed=sensors;
    if(menu>=0 || help>=0 || sensorPage || touchBlocked_) {routed.touch.down=false;routed.contact=0;routed.motion=0;}
    apps.tick(dt,now,routed,material,enabled,node);
    apps.tickLoom(dt,routed,members,now,enabled);
    bool clockFresh=false;for(const auto& p:members.items)if(enabled && p.id==leader_ && p.fresh(now))clockFresh=true;
    apps.capture(now,sensors,material,enabled?members.count(now):0,clock.errorMs,clock.acquired && leader_!=node && clockFresh && uint32_t(now-clockSeen_)<1000);
    if(enabled && radioReady && !radio().busy())sendNext(now);
    for(uint16_t n=0;n<192 && Serial.available();++n)if(console_.feed(Serial.read()))handleConsole(now);
  }
  float ambient() const {
    float wave=apps.active==1?(apps.rhythm.hit(apps.rhythm.step(clock.beat))?.9f:.15f):apps.active==2?.2f+.7f*apps.weave.value:.25f+.35f*(1+sinf(apps.gardenState.phase*garden::Tau));
    return brightness*wave;
  }
  float ambientPhase() const {return apps.active==1?clock.beat-floor(clock.beat):apps.active==2?apps.weave.rotation:apps.gardenState.phase;}
  template<class Canvas> void render(Canvas& c,int) {
    uint32_t now=millis();
    if(int32_t(startupUntil_-now)>0) {c.fillScreen(0);centered(c,"DOUBLE CLICK",86);centered(c,"FOR GALLERY",116,garden::identityColor(node));return;}
    if(menu>=0) {renderMenu(c,menu);return;}
    if(help>=0) {renderHelp(c,apps.active,help);return;}
    if(sensorPage) {
      c.fillScreen(0);centered(c,"SENSORS",48,0xBDF7);char line[24];
      if(material.fresh)snprintf(line,sizeof(line),"RSSI %.0f dBm",double(material.smoothed));else snprintf(line,sizeof(line),"RSSI WAIT");
      centered(c,line,84,garden::identityColor(node));snprintf(line,sizeof(line),"PEERS %u",members.count(now));centered(c,line,112);
      snprintf(line,sizeof(line),"LEADER %u",leader_);centered(c,line,140);centered(c,"CLICK TO RETURN",180,0x8410);return;
    }
    if(apps.active==0)garden::renderInstallation(c,240,apps.gardenState,apps.gardenPeers,node,apps.particles,material,enabled,navigation.button.held,now,apps.motion,navigation.button.clutched);
    else if(apps.active==1)renderRhythm(c,apps.rhythm,members,clock,node,now,enabled);
    else if(apps.active==2)renderWeave(c,apps.weave,node,material,navigation.button.held);
    else if(apps.active==4)renderLoom(c,apps.loom,members,node,now,enabled);
    else if(apps.active==6)metrics::render(c,apps.metricsLens,garden::identityColor(node),now);
    else renderTrace(c,apps.active==3?apps.microscope:apps.observatory,apps.history,node,apps.active==3);
  }
  void report(int width,bool touchReady) {
    width_=width;uint32_t now=millis(),elapsed=uint32_t(now-reportAt_);if(elapsed<reportInterval_)return;
    if(reportInterval_==50 && elapsed<200)reportAt_+=50;else reportAt_=now;
    if(uint32_t(now-fpsAt_)>=1000) {fps_=(frames-lastFrames_)*1000.f/uint32_t(now-fpsAt_);lastFrames_=frames;fpsAt_=now;}
    if(Serial.availableForWrite()<3000)return;
    Serial.printf("{\"project\":\"gallery\",\"version\":\"0.3.2\",\"state_schema\":1,\"app\":\"%s\",\"app_id\":%u,\"node\":%u,\"session\":%lu,\"uptime_ms\":%lu,\"width\":%d,",appName(apps.active),appId(apps.active),node,(unsigned long)session,(unsigned long)now,width);
    Serial.printf("\"radio_ready\":%s,\"touch_ready\":%s,\"enabled\":%s,\"peers\":%u,\"leader\":%u,\"conflicts\":%lu,\"received\":%lu,\"rejected\":%lu,\"hello_received\":%lu,\"tx_completed\":%lu,\"frames\":%lu,\"fps\":%.1f,",truth(radioReady),truth(touchReady),truth(enabled),members.count(now),leader_,(unsigned long)members.conflicts,(unsigned long)received,(unsigned long)members.rejected,(unsigned long)helloReceived_,(unsigned long)radio().completed(),(unsigned long)frames,double(fps_));
    Serial.printf("\"render_p95_us\":%lu,\"render_max_us\":%lu,\"input_p95_us\":%lu,\"input_max_us\":%lu,\"radio_drops\":%lu,\"signal_drops\":%lu,\"heap\":%u,",(unsigned long)renderTiming.p95(),(unsigned long)renderTiming.maximum,(unsigned long)inputTiming.p95(),(unsigned long)inputTiming.maximum,(unsigned long)radio().drops(),(unsigned long)radio().signalDrops(),ESP.getFreeHeap());
    Serial.printf("\"rssi_valid\":%s,\"rssi_dbm\":",truth(material.fresh));if(material.fresh)Serial.printf("%.1f",double(material.smoothed));else Serial.print("null");
    Serial.printf(",\"channel\":%u,\"long_range\":%s,\"radio_pending\":%s,\"tx_power_dbm\":%.2f",radio().channel(),truth(radio().longRange()),truth(requestedChannel_!=0 || requestedPower_!=0),double(txPower_*.25f));
    Serial.printf(",\"rssi_samples\":%lu,\"sensor_motion\":%.3f,\"touching\":%s,\"bpm\":%.2f,\"beat\":%.5f,\"clock_arrival_error_ms\":%.1f,\"tempo_pending\":%s,\"tempo_failures\":%lu,",(unsigned long)material.samples,double(sensors.motion),truth(sensors.touch.down),double(clock.bpm),clock.beat,double(clock.errorMs),truth(tempoPending_||tempoDirty_),(unsigned long)tempoFailures_);
    Serial.printf("\"history_samples\":%u,\"history_cursor_age\":%u,\"history_live\":%s,\"trace_channel\":%u,\"trace_scale\":%u,\"loom_energy\":%.3f,\"loom_frozen\":%s,",apps.history.count,(apps.active==3?apps.microscope:apps.observatory).age(apps.history),truth((apps.active==3?apps.microscope:apps.observatory).live),(apps.active==3?apps.microscope:apps.observatory).channel,(apps.active==3?apps.microscope:apps.observatory).scale,double(apps.loom.energy),truth(apps.loom.frozen));
    const auto& metric=apps.metricsLens.slots[apps.metricsLens.selected];
    Serial.print("\"metric_host_wifi\":true,");
    const auto& auxiliary=apps.metricsLens.slots[apps.metricsLens.slotAt(2)];
    Serial.printf("\"metric_aux_value\":%.6g,\"metric_aux_fresh\":%s,",double(auxiliary.value),truth(auxiliary.valid(now)));
    const auto& lens=apps.metricsLens;uint8_t fresh=0;
    for(uint8_t i=0;i<lens.visible();++i)if(lens.slots[lens.slotAt(i)].valid(now))++fresh;
    const auto& pair=lens.plots[lens.page];
    uint8_t charts=lens.pageCount?(pair.epoch==lens.configEpoch && pair.revision && pair.window==lens.window?2:0):(metric.plotRevision && metric.window==lens.window?1:0);
    Serial.printf("\"metric_page\":%u,\"metric_page_count\":%u,\"metric_config_epoch\":%lu,\"metric_visible\":%u,\"metric_visible_fresh\":%u,\"metric_visible_charts\":%u,\"metric_pair_revision\":%lu,\"metric_held\":%s,",lens.page,lens.pageCount,(unsigned long)lens.configEpoch,lens.visible(),fresh,charts,(unsigned long)pair.revision,truth(lens.held));
    Serial.printf("\"metric_value\":%.6g,\"metric_flags\":%u,",double(metric.value),metric.flags);
    Serial.printf("\"metric_slot\":%u,\"metric_window\":%u,\"metric_epoch\":%lu,\"metric_revision\":%lu,\"metric_plot_revision\":%lu,\"metric_plot_window\":%u,\"metric_stale\":%s,\"metric_packets\":%lu,\"metric_rejected\":%lu,",apps.metricsLens.selected,apps.metricsLens.window,(unsigned long)metric.epoch,(unsigned long)metric.revision,(unsigned long)metric.plotRevision,metric.window,truth(metric.stale(now)),(unsigned long)apps.metricsLens.accepted,(unsigned long)apps.metricsLens.rejected);
    Serial.printf("\"length\":%u,\"rotation\":%u,\"pattern\":%lu,\"muted\":%s,\"source\":%u,\"intensity\":%.3f,\"weave_value\":%.3f,\"frequency_hz\":%.3f,\"coupling\":%.3f,\"mode\":\"%s\",\"menu\":%d,\"help\":%d,\"visit\":%lu,\"brightness\":%.3f}\n",apps.rhythm.length,apps.rhythm.rotation,(unsigned long)apps.rhythm.pattern,truth(apps.rhythm.muted),apps.weave.source,double(apps.weave.intensity),double(apps.weave.value),double(apps.gardenState.frequency),double(apps.gardenState.coupling),garden::modeName(apps.gardenState.mode),menu,help,(unsigned long)visit_,double(brightness));
  }
private:
  const uint8_t broadcast_[6]={255,255,255,255,255,255};
  EspNowTransport& radio() {return EspNowTransport::instance();}
  static const char* truth(bool b) {return b?"true":"false";}
  Console console_;
  DialMotion gardenDial_;
  uint8_t requestedChannel_=0;bool requestedLR_=true;
  uint8_t txPower_=78,requestedPower_=0;
  uint16_t sequence_=0,leader_=0,width_=240;
  uint32_t tickAt_=0,visit_=0,helloAt_=0,stateAt_=0,clockAt_=0,inputAt_=0,reportAt_=0,fpsAt_=0,lastFrames_=0,startupUntil_=0;
  uint32_t helloReceived_=0,clockSeen_=0;
  uint32_t reportInterval_=1000,requestCounter_=0,tempoId_=0,tempoAt_=0,tempoFailures_=0;
  float fps_=0,desiredTempo_=120;uint16_t sentTempo_=0,tempoTarget_=0;uint32_t tempoSession_=0;
  uint8_t tempoAttempts_=0,ack_[12]{};bool ackPending_=false,tempoPending_=false,tempoDirty_=false,touchBlocked_=false;
  void clearInput() {navigation.cancel();touchBlocked_=sensors.touch.down;apps.gardenState.touching=false;apps.gardenState.pressed=false;apps.rhythm.touched=-1;apps.loom.touching=false;apps.microscope.seeking=false;apps.metricsLens.touchDown=false;}
  void transmit(uint16_t app,Kind kind,const uint8_t* p,uint8_t size,uint32_t now) {
    Header h{kind,0,app,node,session,sequence_++,now};uint8_t frame[MaxFrame];
    size_t count=circle::encode(h,p,size,frame,sizeof(frame));if(count)radio().send(broadcast_,frame,count);
  }
  void receive(uint32_t now) {
    RadioPacket packet;
    for(uint8_t n=0;n<32 && radio().receive(packet);++n) {
      View f{};if(!circle::decode(packet.data,packet.size,f) || f.header.flags) {++members.rejected;continue;}
      if(f.header.app==ShellId && f.header.kind==Kind::Hello) {
        if(f.size!=17 || memcmp(f.payload,"CGAL",4) || f.payload[4]!=1 || read32(f.payload+5)!=groupId) {++members.rejected;continue;}
        if(members.hello(node,f.header,packet.mac,read16(f.payload+9),read32(f.payload+11),now))++helloReceived_;continue;
      }
      auto* peer=members.find(packet.mac);
      if(!peer || !peer->present(now) || peer->id!=f.header.sender || peer->session!=f.header.session) {++members.rejected;continue;}
      if(f.header.kind==Kind::State && appIndex(f.header.app)>=0 && members.snapshot(*peer,f,now)) {
        ++received;
        if(apps.active==0 && peer->app==256) {
          apps.gardenPeers.hello(node,peer->id,peer->mac,peer->session,now);
          apps.gardenPeers.snapshot(peer->id,peer->mac,peer->session,f.header.sequence,f.payload,f.size,now);
        }
      } else if(f.header.app==ShellId && f.header.kind==Kind::Clock && peer->id==members.leader(node,now)) {
        if(clock.receive(f.payload,f.size))clockSeen_=now;
      } else if(f.header.app==ShellId && f.header.kind==Kind::Command)receiveTempo(*peer,f,now);
      else if(f.header.app==ShellId && f.header.kind==Kind::Ack && f.size==12 && f.payload[0]==1 && tempoPending_ &&
        peer->id==tempoTarget_ && peer->session==tempoSession_ && read32(f.payload+1)==tempoId_ && read16(f.payload+5)==node && read32(f.payload+7)==session) {
        tempoPending_=false;if(!f.payload[11]) {++tempoFailures_;tempoDirty_=false;}
        else tempoDirty_=lroundf(desiredTempo_*100)!=sentTempo_;
      }
    }
  }
  void setTempo(float value) {desiredTempo_=fminf(240,fmaxf(40,value));tempoDirty_=true;}
  void receiveTempo(Member& peer,const View& f,uint32_t) {
    if(f.size!=13 || f.payload[0]!=1 || read16(f.payload+7)!=node || read32(f.payload+9)!=session || members.leader(node,millis())!=node)return;
    uint32_t id=read32(f.payload+1);uint16_t value=read16(f.payload+5);
    bool apply=false;bool valid=peer.tempoAction(id,value,apply);
    if(apply)clock.bpm=value/100.f;
    ack_[0]=1;write32(ack_+1,id);write16(ack_+5,peer.id);write32(ack_+7,peer.session);ack_[11]=valid;ackPending_=true;
  }
  void sendNext(uint32_t now) {
    if(ackPending_) {transmit(ShellId,Kind::Ack,ack_,12,now);ackPending_=false;return;}
    if(uint32_t(now-helloAt_)>=1000+(node*37)%200) {
      uint8_t p[17]={'C','G','A','L',1};write32(p+5,groupId);write16(p+9,appId(apps.active));write32(p+11,visit_);write16(p+15,width_);
      transmit(ShellId,Kind::Hello,p,17,now);helloAt_=now;return;
    }
    if(leader_!=node && tempoDirty_ && !tempoPending_) {
      for(auto& p:members.items)if(p.id==leader_ && p.present(now)) {
        tempoPending_=true;tempoDirty_=false;tempoId_=++requestCounter_;sentTempo_=lroundf(desiredTempo_*100);
        tempoTarget_=p.id;tempoSession_=p.session;tempoAttempts_=0;tempoAt_=now-400;break;
      }
    }
    if(tempoPending_ && uint32_t(now-tempoAt_)>=350) {
      if(tempoAttempts_>=5 || tempoTarget_!=leader_) {tempoPending_=false;tempoDirty_=false;++tempoFailures_;return;}
      uint8_t p[13]={1};write32(p+1,tempoId_);write16(p+5,sentTempo_);write16(p+7,tempoTarget_);write32(p+9,tempoSession_);
      transmit(ShellId,Kind::Command,p,13,now);++tempoAttempts_;tempoAt_=now;return;
    }
    if(leader_==node && int32_t(now-clockAt_)>=0) {
      uint8_t p[9];clock.encode(p);transmit(ShellId,Kind::Clock,p,9,now);clockAt_=now+185+esp_random()%31;return;
    }
    uint16_t interval=max(50U,(1000U*(members.count(now)+1)+119)/120);
    if(int32_t(now-stateAt_)>=0) {
      uint8_t p[24];uint8_t size=apps.encode(p);transmit(appId(apps.active),Kind::State,p,size,now);
      if(uint32_t(now-stateAt_)>interval*2)stateAt_=now;
      stateAt_+=int(interval)+int(esp_random()%13)-6;
    }
  }
  bool saveApp(uint8_t index) {
    uint8_t p[40]{};uint8_t size=0;
    if(index==0) {garden::encodeSettings(apps.gardenState,true,brightness,-90,-35,p);size=garden::SettingsSize;}
    else if(index==1) {apps.rhythm.encode(p);size=8;}
    else if(index==2) {apps.weave.encode(p);size=7;}
    else if(index==4) {apps.loom.encode(p);p[1]&=6;size=10;}
    else if(index==6) {apps.metricsLens.encode(p);size=4;}
    else {(index==3?apps.microscope:apps.observatory).encode(p);p[3]=0;size=4;}
    uint16_t crc=crc16(p,size);write16(p+size,crc);size+=2;
    Preferences prefs;const char* ns=settingsNamespace(index);
    if(!prefs.begin(ns,false))return false;bool ok=prefs.putBytes("state",p,size)==size;prefs.end();return ok;
  }
  bool loadApp(uint8_t index) {
    uint8_t p[40];Preferences prefs;const char* ns=settingsNamespace(index);
    if(!prefs.begin(ns,true))return false;size_t size=prefs.getBytes("state",p,sizeof(p));prefs.end();
    if(size<3 || read16(p+size-2)!=crc16(p,size-2))return false;
    if(index==0) {bool on;float bright;int8_t low,high;float phase=apps.gardenState.phase;
      bool ok=garden::decodeSettings(p,size-2,apps.gardenState,on,bright,low,high);apps.gardenState.phase=phase;return ok;}
    if(index==1)return apps.rhythm.decode(p,size-2);
    if(index==2)return apps.weave.decode(p,size-2);
    if(index==4)return apps.loom.decode(p,size-2);
    if(index==6)return apps.metricsLens.decode(p,size-2);
    return (index==3?apps.microscope:apps.observatory).decode(p,size-2);
  }
  static const char* settingsNamespace(uint8_t index) {
    static const char* names[]={"cg-garden-v1","cg-rhythm-v1","cg-weave-v1","cg-time-v1","cg-loom-v1","cg-observe-v1","cg-metrics-v1"};return names[index];
  }
  bool save() {
    bool ok=saveApp(apps.active);Preferences p;if(!p.begin("cg-shell-v1",false))return false;
    ok=(p.putFloat("brightness",brightness)==sizeof(float)) && ok;
    ok=(p.putFloat("tempo",clock.bpm)==sizeof(float)) && ok;
    ok=(p.putBool("enabled",enabled)==1) && ok;p.end();return ok;
  }
  static bool number(const char* text,float& value,float low,float high) {
    char* end;value=strtof(text,&end);return end!=text && !*end && isfinite(value) && value>=low && value<=high;
  }
  bool command(const char* text,uint32_t now) {
    if(!strcmp(text,"state"))return true;
    if(!strncmp(text,"metric ",7) || !strncmp(text,"mplot ",6) || !strncmp(text,"mpage ",6)) {
      bool chart=!strncmp(text,"mplot ",6),page=!strncmp(text,"mpage ",6);const char* hex=text+(chart || page?6:7);size_t count=strlen(hex)/2;
      if(strlen(hex)!=(page?44:chart?74:82))return false;uint8_t data[41];
      for(size_t i=0;i<count;++i) {
        auto nibble=[](char ch)->int {return ch>='0'&&ch<='9'?ch-'0':ch>='a'&&ch<='f'?ch-'a'+10:-1;};
        int a=nibble(hex[i*2]),b=nibble(hex[i*2+1]);if(a<0 || b<0)return false;data[i]=(a<<4)|b;
      }
      return page?apps.metricsLens.configure(data,count):apps.metricsLens.ingest(data,count,now,chart);
    }
    if(!strncmp(text,"metric-slot ",12)) {float v;if(number(text+12,v,0,7) && v==floorf(v)) {apps.metricsLens.selectSlot(v);return true;}return false;}
    if(!strncmp(text,"metric-page ",12)) {float v;if(number(text+12,v,0,3) && v==floorf(v))return apps.metricsLens.selectPage(v);return false;}
    if(!strncmp(text,"metric-window ",14)) {float v;if(number(text+14,v,0,2) && v==floorf(v)) {apps.metricsLens.window=v;apps.metricsLens.held=false;return true;}return false;}
    const char* profiles[]={"1 lr","6 lr","11 lr","1 standard","6 standard","11 standard"};
    if(!strncmp(text,"radio ",6))for(uint8_t i=0;i<6;++i)if(!strcmp(text+6,profiles[i])) {
      if(requestedChannel_)return false;requestedChannel_=i%3==0?1:i%3==1?6:11;requestedLR_=i<3;return true;
    }
    if(!strcmp(text,"save"))return save();
    if(!strcmp(text,"load")) {bool ok=loadApp(apps.active);if(ok)clearInput();return ok;}
    if(!strcmp(text,"record on")) {reportInterval_=50;return true;}
    if(!strcmp(text,"record off")) {reportInterval_=1000;return true;}
    if(!strcmp(text,"network on")) {enabled=true;helloAt_=now-2000;return true;}
    if(!strcmp(text,"network off")) {enabled=false;return true;}
    if(!strcmp(text,"menu on")) {menu=apps.active;help=-1;sensorPage=false;clearInput();return true;}
    if(!strcmp(text,"menu off")) {menu=-1;help=-1;sensorPage=false;clearInput();return true;}
    if(!strcmp(text,"help on")) {menu=-1;help=0;clearInput();return true;}
    if(!strncmp(text,"app ",4))for(uint8_t i=0;i<AppCount;++i)if(!strcmp(text+4,appName(i))) {select(i,now);return true;}
    float value;
    if(!strncmp(text,"tx-power ",9) && number(text+9,value,2,19.5f) && value*4==floorf(value*4)) {requestedPower_=lroundf(value*4);return true;}
    if(!strncmp(text,"tempo ",6) && number(text+6,value,40,240)) {setTempo(value);return true;}
    if(!strncmp(text,"brightness ",11) && number(text+11,value,0,.3f)) {brightness=value;return true;}
    if(apps.active==0) {
      if(!strncmp(text,"frequency ",10) && number(text+10,value,.05f,4)) {apps.gardenState.frequency=value;return true;}
      if(!strncmp(text,"coupling ",9) && number(text+9,value,0,1)) {apps.gardenState.coupling=value;return true;}
      const char* modes[]={"race","duet","repel","field","gravity"};
      if(!strncmp(text,"mode ",5))for(uint8_t i=0;i<5;++i)if(!strcmp(text+5,modes[i])) {apps.gardenState.mode=garden::Mode(i);return true;}
    }
    if(apps.active==1) {
      if(!strncmp(text,"steps ",6) && number(text+6,value,4,32) && value==floorf(value)) {apps.rhythm.setLength(value);return true;}
      if(!strcmp(text,"mute on") || !strcmp(text,"mute off")) {apps.rhythm.muted=text[6]=='n';return true;}
      if(!strncmp(text,"pattern ",8)) {char* end;errno=0;unsigned long bits=strtoul(text+8,&end,10);if(errno || text[8]<'0' || text[8]>'9' || end==text+8 || *end || bits>0xffffffffUL)return false;apps.rhythm.pattern=bits;return true;}
    }
    if(apps.active==2) {
      if(!strncmp(text,"intensity ",10) && number(text+10,value,0,1)) {apps.weave.intensity=value;return true;}
      const char* sources[]={"signal","touch","motion"};
      if(!strncmp(text,"source ",7))for(uint8_t i=0;i<3;++i)if(!strcmp(text+7,sources[i])) {apps.weave.source=Weave::Source(i);return true;}
    }
    if(apps.active==3 || apps.active==5) {
      TraceView& view=apps.active==3?apps.microscope:apps.observatory;
      if(!strncmp(text,"trace-channel ",14) && number(text+14,value,0,4) && value==floorf(value)) {view.channel=value;return true;}
      if(!strncmp(text,"trace-scale ",12) && number(text+12,value,0,5) && value==floorf(value)) {view.scale=value;return true;}
      if(!strncmp(text,"scrub ",6) && number(text+6,value,0,599) && value==floorf(value)) {view.live=false;view.cursor=apps.history.newest-min(uint16_t(value),uint16_t(apps.history.count?apps.history.count-1:0));return true;}
      if(!strcmp(text,"live on")) {view.live=true;return true;}
      if(!strcmp(text,"live off")) {view.live=false;view.cursor=apps.history.newest;return true;}
      if(!strcmp(text,"bookmark")) {view.mark(apps.history);return true;}
    }
    if(apps.active==4) {
      if(!strncmp(text,"flow ",5) && number(text+5,value,0,1)) {apps.loom.energy=value;return true;}
      if(!strcmp(text,"freeze on") || !strcmp(text,"freeze off")) {apps.loom.frozen=text[8]=='n';return true;}
    }
    return false;
  }
  void handleConsole(uint32_t now) {
    Console::Request r;if(!console_.request(r))return;
    bool ok=false;const char* status="rejected";
    if(r.session!=session)status="session_mismatch";
    else {
      int prior=console_.prior(r);
      if(prior==-2)status="request_id_conflict";
      else if(prior!=0) {ok=prior>0;status="cached";}
      else {ok=command(r.command,now);console_.remember(r,ok);status=ok?"accepted":"rejected";}
    }
    Serial.printf("{\"type\":\"reply\",\"node\":%u,\"session\":%lu,\"request_id\":%lu,\"ok\":%s,\"status\":\"%s\"}\n",node,(unsigned long)session,(unsigned long)r.id,truth(ok),status);
  }
};
} // namespace gallery
} // namespace circle
