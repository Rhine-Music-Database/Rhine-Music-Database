// Independent acceptance checks for issue 238. Uses only public playback and storage interfaces.
#include "AppStorage.h"
#include "Host.h"
#include "MusicApi.h"
#include "MusicPlayer.h"
#include "PlaybackService.h"
#include "SettingsSchema.h"
#include "TransitionTestTrack.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QTemporaryDir>
#include <QThread>
#include <cmath>
#include <cstdlib>
#include <functional>

using namespace SettingsSchema;
namespace {
int passed = 0, failed = 0;
QStringList failedNames;
void expect(bool ok, const QString &name, const QString &detail = {}) {
    if (ok) ++passed; else { ++failed; failedNames.append(name); }
    qInfo().noquote() << (ok ? "PASS:" : "FAIL:") << name;
    for (int i = 0; i < detail.size(); i += 90) qInfo().noquote() << "  detail:" << detail.mid(i, 90);
}
QString compact(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QString wireText(const MusicPlayer &p) { return QString::fromUtf8(QJsonDocument(p.sessionState()).toJson(QJsonDocument::Compact)); }
QJsonObject localized(const class Rig &r, QJsonObject wire);
QJsonObject parse(const QString &s) { return QJsonDocument::fromJson(s.toUtf8()).object(); }
QJsonObject media(Host &h) { return QJsonObject::fromVariantMap(h.mediaState()); }
QString idState(const QJsonObject &wire) { return wire.value("current").toObject().value("id").toString(); }
qint64 qint(const QJsonObject &o, const QString &key) {
    const auto v = o.value(key);
    return v.isDouble() ? qRound64(v.toDouble()) : -1;
}
void setLaunch(Host &h, const QString &resume, const QString &autoplay) {
    h.setPreference("resume-playback", resume);
    h.setPreference("autoplay-on-launch", autoplay);
}
QJsonObject song(const QString &id, const QString &url, double duration = 32300.) {
    return QJsonObject{{"kind","song"},{"provider","local"},{"id",id},{"title",id},{"album","Issue 238"},
                       {"artist","Synthetic artist"},{"url",QUrl::fromLocalFile(url).toString()},{"duration",duration}};
}
bool writeShortWav(const QString &path, int ms) {
    QFile f(path); if (!f.open(QIODevice::WriteOnly)) return false;
    QDataStream s(&f); s.setByteOrder(QDataStream::LittleEndian);
    const quint16 ch=1; const quint32 rate=16000; const quint32 frames=rate*ms/1000; const quint32 bytes=frames*2;
    s.writeRawData("RIFF",4); s<<quint32(36+bytes); s.writeRawData("WAVEfmt ",8); s<<quint32(16)<<quint16(1)<<ch<<rate<<quint32(rate*2)<<quint16(2)<<quint16(16); s.writeRawData("data",4); s<<bytes;
    for (quint32 i=0;i<frames;++i) s<<qint16(0);
    return s.status()==QDataStream::Ok;
}

struct Rig {
    QTemporaryDir temp;
    QString wav;
    Host host;
    MusicApi api;
    MusicPlayer player;
    QElapsedTimer clock;
    Rig() : temp(), wav(temp.filePath("pulse.wav")), host(temp.path(), false), api(&host), player(&host, &api) {
        host.fixture = [](const QString &, const QJsonObject &) { return QJsonObject{{"body", QJsonObject{{"code",503}}}}; };
        host.setProvider("local"); api.provider = "local";
        TransitionTestTrack::writePulseTrack(wav, 120); clock.start();
    }
    void tick() { player.tick(clock.elapsed() / 1000.0, true); }
    void pump(int ms) { QElapsedTimer t; t.start(); while (t.elapsed()<ms) { QCoreApplication::processEvents(); tick(); QThread::msleep(4); } }
    QJsonObject alpha() const { return song("alpha", wav); }
    QJsonObject beta() const { return song("beta", wav); }
};
bool waitFor(Rig &r, int ms, const std::function<bool()> &pred) { QElapsedTimer t; t.start(); while (t.elapsed()<ms) { r.pump(20); if (pred()) return true; } return pred(); }

QJsonObject localized(const Rig &r, QJsonObject wire) {
    auto current = wire.value("current").toObject();
    if (!current.isEmpty()) { current["url"] = QUrl::fromLocalFile(r.wav).toString(); wire["current"] = current; }
    auto queue = wire.value("queue").toArray();
    for (int i = 0; i < queue.size(); ++i) {
        auto item = queue.at(i).toObject();
        if (!item.isEmpty()) { item["url"] = QUrl::fromLocalFile(r.wav).toString(); queue[i] = item; }
    }
    wire["queue"] = queue;
    return wire;
}

void checkSchemaAndHost() {
    qInfo().noquote() << "SECTION schema and persisted preferences";
    Rig r;
    SettingsContext readCtx; readCtx.host = &r.host;
    for (const QString &id : {QString("resume-playback"),QString("autoplay-on-launch")}) {
        const auto *d = SettingsSchema::find(id);
        expect(d != nullptr, QString("schema exposes %1").arg(id)); if (!d) continue;
        expect(d->section==SettingsSchema::SectionId::Playback && d->kind==SettingsSchema::SettingKind::Choice && d->storage==SettingsSchema::StorageType::OnOff,
               QString("%1 is an OnOff playback setting").arg(id));
        expect(d->binding.kind==SettingsSchema::BindingKind::Preference && d->binding.preferenceKey==id && d->binding.actionPrefix==QString("setting:")+id+":",
               QString("%1 uses the shared preference action contract").arg(id), d->binding.actionPrefix);
        expect(d->defaultValue==QString("off") && SettingsSchema::normalize(*d,readCtx,"on")=="on" && SettingsSchema::normalize(*d,readCtx,"off")=="off" && SettingsSchema::normalize(*d,readCtx,"bogus")=="off",
               QString("%1 defaults off and normalizes only the two valid states").arg(id));
        const auto choices=SettingsSchema::choices(*d,readCtx); QStringList vals,names;
        for (const auto &c: choices) { vals<<c.value; names<<c.label; }
        vals.sort(); names.sort(); QStringList wantedValues{"off","on"}, wantedNames{QString::fromUtf8("关闭"),QString::fromUtf8("开启")}; wantedNames.sort();
        expect(vals==wantedValues && names==wantedNames, QString("%1 offers localized off/on choices").arg(id),vals.join(",")+"/"+names.join(","));
        expect(d->titleZh==QString::fromUtf8("记录播放进度") || d->titleZh==QString::fromUtf8("启动时自动播放"), QString("%1 has distinct localized title").arg(id),d->titleZh);
        expect(SettingsSchema::visible(*d,readCtx),QString("%1 is visible in ordinary settings context").arg(id));
        expect(Host::isPreferenceKey(id),QString("%1 is in Host preference whitelist").arg(id));
    }
    const QString ids[] = {"resume-playback","autoplay-on-launch"};
    for (const auto &id:ids) {
        r.host.setPreference(id,"on");
        Host another(r.temp.path(),false); another.fixture=r.host.fixture; another.setProvider("local");
        expect(another.preference(id)=="on",QString("%1 on survives a fresh Host").arg(id));
        const auto *d=SettingsSchema::find(id);
        if (d) { auto v=SettingsSchema::read(*d,readCtx); expect(v.valid && v.boolean && v.canonical=="on" && !v.isDefault,QString("%1 reads explicit on as a live boolean").arg(id),compact(QJsonObject{{"valid",v.valid},{"boolean",v.boolean},{"canonical",v.canonical}})); }
        r.host.setPreference(id,"off");
        Host again(r.temp.path(),false); again.fixture=r.host.fixture; again.setProvider("local");
        expect(again.preference(id)=="off",QString("%1 off survives a fresh Host").arg(id));
    }
    // Missing keys are the upgrade path, not an explicit off written by this test.
    AppStorage::settings().remove("panel/resume-playback"); AppStorage::settings().remove("panel/autoplay-on-launch"); AppStorage::settings().sync();
    Host old(r.temp.path(),false); old.fixture=r.host.fixture; old.setProvider("local");
    const auto *a=SettingsSchema::find("resume-playback"); const auto *b=SettingsSchema::find("autoplay-on-launch");
    if (a&&b) {
        SettingsContext upgradeCtx; upgradeCtx.host=&old;
        const auto va=SettingsSchema::read(*a,upgradeCtx), vb=SettingsSchema::read(*b,upgradeCtx);
        expect(!va.boolean && !vb.boolean && va.isDefault && vb.isDefault && old.preference("resume-playback").isEmpty() && old.preference("autoplay-on-launch").isEmpty(),"missing legacy keys resolve to independent default off");
    }
}

struct Generated { QString raw; qint64 pausedPosition=0; qint64 duration=0; };
Generated produceRig(Rig &r) {
    setLaunch(r.host,"on","off");
    const auto a=r.alpha(), b=r.beta();
    r.player.play(a,QJsonArray{a,b});
    const bool started=waitFor(r,4500,[&]{ auto m=media(r.host); return m.value("playing").toBool() && m.value("position").toDouble()>280.; });
    r.player.seek(.5);
    r.pump(500);
    r.player.setPaused(true);
    r.pump(400);
    Generated g; g.raw=wireText(r.player); g.pausedPosition=qint(r.player.state,"position"); g.duration=qint(r.player.state,"duration");
    if (!started) qInfo().noquote() << "INFO real audio did not start during generation" << compact(r.player.state) << compact(media(r.host));
    return g;
}

void checkFourWayMatrix(const Generated &g) {
    qInfo().noquote() << "SECTION four-way cold restore matrix";
    const QJsonObject savedWire=parse(g.raw);
    const qint64 saved=qint(savedWire,"playbackPositionMs");
    expect(g.pausedPosition>14000 && g.duration>=32000,"synthetic playback reaches real paused mid-track position",QString("paused=%1 duration=%2").arg(g.pausedPosition).arg(g.duration));
    expect(saved>14000 && std::abs(saved-g.pausedPosition)<=120,"resume-enabled session serializes the live paused position in milliseconds",QString("wire=%1 actual=%2").arg(saved).arg(g.pausedPosition));
    for (int bits=0;bits<4;++bits) {
        const bool resume=(bits&1)!=0, autoplay=(bits&2)!=0;
        const QString label=QString("resume %1 / autoplay %2").arg(resume?"on":"off",autoplay?"on":"off");
        Rig r; setLaunch(r.host,resume?"on":"off",autoplay?"on":"off");
        const QJsonObject source=localized(r,savedWire);
        r.player.restoreSessionState(source);
        int samples=0; qint64 firstSound=-1; qint64 maxSound=0; bool soundedWhileForbidden=false; qint64 peakPosition=0;
        QElapsedTimer t; t.start();
        while (t.elapsed()<1800) {
            QCoreApplication::processEvents(); r.tick(); ++samples;
            const auto m=media(r.host); const qint64 mp=qint(m,"position"); const bool playing=m.value("playing").toBool();
            if (playing) { if (firstSound<0) firstSound=mp; maxSound=qMax(maxSound,mp); }
            peakPosition=qMax(peakPosition,mp);
            if (!autoplay && playing) soundedWhileForbidden=true;
            QThread::msleep(4);
        }
        const qint64 pos=qint(r.player.state,"position"); const bool requested=r.player.state.value("requested").toBool();
        const bool playing=r.player.state.value("playing").toBool();
        expect(idState(parse(wireText(r.player)))=="alpha" && r.player.queue.items().size()==2 && r.player.mode==source.value("mode").toString("all"),
               label+": restores current track, two-item queue and saved mode",wireText(r.player).left(240));
        expect(samples>20 && !r.player.failed,"application pump drove real local decoder without failure",QString("samples=%1 state=%2").arg(samples).arg(compact(r.player.state)));
        if (!resume) {
            if (autoplay) {
                expect(requested && firstSound>=0 && firstSound<=500,"autoplay alone starts at the beginning",QString("requested=%1 firstSound=%2 pos=%3").arg(requested).arg(firstSound).arg(pos));
            } else {
                expect(!requested && !soundedWhileForbidden && firstSound<0 && std::llabs(pos)<=120,"both switches off load at start paused with no audible sample",QString("requested=%1 pos=%2 peak=%3").arg(requested).arg(pos).arg(peakPosition));
            }
        } else {
            const qint64 anchor=saved>0?saved:g.pausedPosition;
            if (!autoplay) {
                expect(!requested && !playing && !soundedWhileForbidden && firstSound<0 && std::llabs(pos-anchor)<=180,
                       label+": restores exact saved position but remains silent and paused",QString("requested=%1 playing=%2 pos=%3 anchor=%4 peak=%5").arg(requested).arg(playing).arg(pos).arg(anchor).arg(peakPosition));
            } else {
                expect(requested && firstSound>=0 && firstSound>=anchor-300 && firstSound<=anchor+900 && pos>=anchor-200,
                       label+": first audible sample is at saved position, never zero-first then seek",QString("requested=%1 firstSound=%2 pos=%3 anchor=%4 maxSound=%5").arg(requested).arg(firstSound).arg(pos).arg(anchor).arg(maxSound));
            }
        }
    }
    // Unknown/corrupt preference values are not truthy.
    { Rig r; setLaunch(r.host,"true","yes"); r.player.restoreSessionState(localized(r,savedWire)); r.pump(500);
      expect(qint(r.player.state,"position")==0 && !r.player.state.value("requested").toBool() && !media(r.host).value("playing").toBool(),"unknown legacy truthy strings do not enable either switch",compact(r.player.state)); }
}

qint64 observeFirstSound(Rig &r, const QJsonObject &wire, int ms=1300) {
    r.player.restoreSessionState(wire); QElapsedTimer t; t.start(); qint64 first=-1;
    while (t.elapsed()<ms) { QCoreApplication::processEvents(); r.tick(); const auto m=media(r.host); if (m.value("playing").toBool() && first<0) first=qint(m,"position"); QThread::msleep(4); }
    return first;
}

void checkCorruption(const Generated &g) {
    qInfo().noquote() << "SECTION corrupt recovery descriptors derived from genuine disk snapshot";
    const QJsonObject real=parse(g.raw);
    struct Case { QString name; QJsonObject wire; };
    QVector<Case> cases;
    auto mutate=[&](const QString &n,const QString &k,const QJsonValue &v){ QJsonObject o=real; o[k]=v; cases.append({n,o}); };
    mutate("negative position", "playbackPositionMs", -1.0);
    mutate("string position", "playbackPositionMs", QString("16000"));
    mutate("null position", "playbackPositionMs", QJsonValue::Null);
    mutate("boolean position", "playbackPositionMs", true);
    mutate("fractional-index-like object position", "playbackPositionMs", QJsonObject{{"ms",16000}});
    mutate("astronomical numeric position", "playbackPositionMs", 1e100);
    mutate("position at or beyond decoded duration", "playbackPositionMs", double(g.duration));
    mutate("mismatched track identity", "playbackTrack", real.value("playbackTrack").toString()+"-other");
    mutate("wrong type track identity", "playbackTrack", 238);
    mutate("string saved duration", "playbackDurationMs", QString("32300"));
    if (real.contains("playbackDurationMs")) { QJsonObject o=real; o["playbackDurationMs"]=double(qint(real,"playbackPositionMs"))-100.; cases.append({"position past recorded playback duration",o}); }
    for (const auto &c:cases) {
        Rig r; setLaunch(r.host,"on","on"); const qint64 first=observeFirstSound(r,localized(r,c.wire),1100); const qint64 pos=qint(r.player.state,"position");
        expect(first>=0 && first<=650 && !r.player.failed,c.name+": safely falls back to start under autoplay",QString("firstSound=%1 statePos=%2 error=%3").arg(first).arg(pos).arg(r.player.state.value("error").toString()));
    }
    { Rig r; setLaunch(r.host,"on","on"); r.player.restoreSessionState({{"current",QJsonObject{{"kind","song"},{"provider","local"},{"id","ghost"},{"url",QUrl::fromLocalFile(r.wav).toString()}}},{"playbackTrack","local:ghost"},{"playbackPositionMs",16000.},{"queue",QJsonArray{QJsonObject{{"id","different"}}}},{"index",9}}); r.pump(700);
      const auto finalState=parse(wireText(r.player));
      expect(!r.player.failed && idState(finalState)=="ghost" && r.player.current.value("id").toString()=="ghost" && r.player.state.value("requested").toBool() && r.player.state.value("position").toInt()>=14000,"inconsistent queue/index metadata never substitutes another playing track",compact(r.player.state)); }
    { Rig r; setLaunch(r.host,"on","on"); const QString trunc=g.raw.left(g.raw.size()/2); r.player.restoreSessionState(parse(trunc)); r.pump(500);
      expect(parse(trunc).isEmpty() && r.player.current.isEmpty() && !media(r.host).value("playing").toBool(),"truncated JSON is ignored without playback or crash"); }
    { Rig r; setLaunch(r.host,"on","on"); QJsonObject empty=r.player.sessionState(); r.player.restoreSessionState(empty); r.pump(350); expect(!media(r.host).value("playing").toBool() && r.player.current.isEmpty(),"empty history with autoplay enabled never emits sound"); }
    { Rig r; setLaunch(r.host,"on","on"); const QJsonObject wire=localized(r,parse(g.raw)); r.player.restoreSessionState(wire); r.player.stop(); r.pump(350);
      const QJsonObject after=parse(wireText(r.player)); expect(!after.contains("playbackPositionMs") || qint(after,"playbackPositionMs")<=0,"explicit stop discards old resume point"); }
}

void checkLifecycle() {
    qInfo().noquote() << "SECTION live ownership, off clears, re-enable and natural completion";
    { Rig r; setLaunch(r.host,"on","on"); auto a=r.alpha(), b=r.beta(); r.player.play(a,QJsonArray{a,b});
      const bool started=waitFor(r,4000,[&]{return qint(r.player.state,"position")>380 && r.player.state.value("playing").toBool();});
      qint64 live=qint(r.player.state,"position"); auto first=parse(wireText(r.player)); qint64 saved=qint(first,"playbackPositionMs");
      expect(started && saved>200 && std::abs(saved-live)<=140,"normal forward playback records its live millisecond position",QString("live=%1 saved=%2").arg(live).arg(saved));
      r.player.seek(.25); r.pump(400); live=qint(r.player.state,"position"); saved=qint(parse(wireText(r.player)),"playbackPositionMs");
      expect(live>7000 && live<9500 && std::llabs(saved-live)<=160,"seek records destination not pre-seek origin",QString("live=%1 saved=%2").arg(live).arg(saved));
      r.host.setPreference("resume-playback","off"); auto hidden=parse(wireText(r.player));
      expect(!hidden.contains("playbackPositionTrack") && !hidden.contains("playbackPositionMs") && !hidden.contains("playbackTrack") && !hidden.contains("playbackDurationMs"),"turning recording off immediately removes all recovery fields",compact(hidden).left(220));
      const qint64 beforeOff=live; r.pump(520); const qint64 advanced=qint(r.player.state,"position"); r.host.setPreference("resume-playback","on"); auto fresh=parse(wireText(r.player)); const qint64 reopened=qint(fresh,"playbackPositionMs");
      expect(advanced>beforeOff+220 && reopened>=beforeOff+180 && std::abs(reopened-advanced)<=170,"re-enabling during a live session records only the new current position",QString("atOff=%1 now=%2 reopened=%3").arg(beforeOff).arg(advanced).arg(reopened));
      r.host.setPreference("resume-playback","off"); r.player.seek(.6); r.pump(300); r.host.setPreference("resume-playback","on"); auto afterBlindSeek=parse(wireText(r.player));
      expect(qint(afterBlindSeek,"playbackPositionMs")>18500,"position changed while recording was off is not replayed from the old checkpoint",QString("reopened=%1 state=%2").arg(qint(afterBlindSeek,"playbackPositionMs")).arg(qint(r.player.state,"position")));
      // Leaving the old track while it plays must never attribute its clock to the new track.
      r.player.seek(.2); r.pump(300); r.player.next(1); const bool betaStarted=waitFor(r,3500,[&]{return r.player.current.value("id").toString()=="beta" && media(r.host).value("playing").toBool() && qint(media(r.host),"position")>180;});
      auto second=parse(wireText(r.player)); qint64 bpos=qint(r.player.state,"position"); qint64 bsave=qint(second,"playbackPositionMs");
      expect(betaStarted && idState(second)=="beta" && second.value("playbackTrack").toString()!=first.value("playbackTrack").toString() && bsave>=0 && bsave<=bpos+140 && bpos<2500,"switching while playing attributes a fresh near-zero clock to the new track",QString("id=%1 position=%2 saved=%3 track=%4").arg(idState(second)).arg(bpos).arg(bsave).arg(second.value("playbackTrack").toString()));
    }
    { Rig r; setLaunch(r.host,"on","on"); const QString path=r.temp.filePath("short.wav"); expect(writeShortWav(path,900),"short synthetic WAV fixture was created");
      auto s=song("short",path,900.); r.player.setMode("off"); r.player.play(s,QJsonArray{s});
      const bool sounded=waitFor(r,2600,[&]{return media(r.host).value("playing").toBool() && qint(media(r.host),"position")>120;});
      r.pump(1600); auto after=parse(wireText(r.player)); const qint64 resumed=qint(after,"playbackPositionMs");
      expect(sounded && (!after.contains("playbackPositionMs") || resumed==0) && (after.value("current").isNull() || after.value("current").toObject().value("id").toString()!="short" || resumed<=0),
             "natural completion does not leave an at-end resume point for the next launch",QString("sounded=%1 current=%2 positionMs=%3 state=%4").arg(sounded).arg(idState(after)).arg(resumed).arg(compact(r.player.state)));
      if (after.contains("playbackPositionMs") && resumed>0) {
          Rig next; setLaunch(next.host,"on","on"); const qint64 first=observeFirstSound(next,localized(next,after),700);
          expect(first>=0 && first<450,"completed track is not restored at its ending",QString("firstSound=%1 badSaved=%2").arg(first).arg(resumed));
      }
    }
}

void checkPendingRace(const Generated &g) {
    qInfo().noquote() << "SECTION pending restore cancellation before decoder is ready";
    const QJsonObject wire=parse(g.raw); const qint64 anchor=qint(wire,"playbackPositionMs");
    { Rig r; setLaunch(r.host,"on","on"); r.player.restoreSessionState(localized(r,wire)); r.player.setPaused(true); bool sounded=false; qint64 first=-1; QElapsedTimer t;t.start();
      while(t.elapsed()<1300){QCoreApplication::processEvents();r.tick();auto m=media(r.host);if(m.value("playing").toBool())sounded=true;if(first<0&&qint(m,"position")>0)first=qint(m,"position");QThread::msleep(4);}
      expect(!sounded && !r.player.state.value("requested").toBool() && std::llabs(qint(r.player.state,"position")-(anchor>0?anchor:g.pausedPosition))<=200,"pause requested immediately after restore wins before any sound or seek-then-play",QString("firstAdvance=%1 pos=%2 state=%3").arg(first).arg(qint(r.player.state,"position")).arg(compact(r.player.state)));
    }
    { Rig r; setLaunch(r.host,"on","on"); r.player.restoreSessionState(localized(r,wire)); QJsonObject beta=r.beta(); r.player.play(beta); int samples=0; bool oldHeard=false; qint64 first=-1; QElapsedTimer t;t.start();
      while(t.elapsed()<1400 && samples<260){QCoreApplication::processEvents();r.tick();auto m=media(r.host);if(m.value("playing").toBool()){if(first<0)first=qint(m,"position");if(m.value("position").toDouble()>4000)oldHeard=true;++samples;}QThread::msleep(4);}
      expect(!oldHeard && r.player.current.value("id").toString()=="beta","replacing the pending restored track cannot emit the old track's saved position",QString("firstSound=%1 oldHeard=%2 current=%3").arg(first).arg(oldHeard).arg(idState(r.player.current)));
    }
}

void checkService(const QString &resources, const QString &wav) {
    qInfo().noquote() << "SECTION actual PlaybackService disk writer, periodic progress, off-clear and final snapshot";
    const QString path=AppStorage::dataDirectory()+"/playback-session.json";
    QFile::remove(path);
    { Host setup(resources,false); setup.fixture=[](const QString &,const QJsonObject&){return QJsonObject{{"body",QJsonObject{{"code",503}}}};}; setup.setProvider("local"); setLaunch(setup,"on","off"); }
    const QString endpoint=QString("rhine-issue238-%1-%2").arg(QCoreApplication::applicationPid());
    PlaybackService service(resources,QString(),false);
    const bool listening=service.listen(endpoint); expect(listening,"real PlaybackService starts isolated local IPC endpoint");
    QLocalSocket socket; socket.connectToServer(endpoint); const bool connected=socket.waitForConnected(1800); expect(connected,"local protocol client connects to owning PlaybackService");
    QByteArray wireResponses;
    auto pump=[&](int ms){QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents();wireResponses+=socket.readAll();QThread::msleep(8);}};
    auto request=[&](const QString &method,const QJsonObject &args){QJsonObject o{{"id",method},{"method",method},{"arguments",args}};socket.write(QJsonDocument(o).toJson(QJsonDocument::Compact)+"\n");socket.flush();};
    auto disk=[&]()->QJsonObject{QFile f(path);if(!f.open(QIODevice::ReadOnly)||f.size()>1024*1024)return {};return QJsonDocument::fromJson(f.readAll()).object();};
    auto replies=[&]()->QString{QStringList out;for(const auto &line:wireResponses.split('\n')){const auto reply=QJsonDocument::fromJson(line).object();if(reply.isEmpty()||reply.contains("snapshot")||reply.contains("patch"))continue;out<<compact(reply);}return out.join(" | ");};
    if (listening&&connected) {
        pump(180);
        request("host.setProvider",{{"provider","local"}}); pump(220);
        const auto a=song("alpha",wav),b=song("beta",wav);
        request("player.play",{{"track",a},{"source",QJsonArray{a,b}},{"index",0}}); pump(260);
        QElapsedTimer wait;wait.start(); while(wait.elapsed()<5000 && qint(disk(),"playbackPositionMs")<650){pump(40);}
        QJsonObject d1=disk(); qint64 p1=qint(d1,"playbackPositionMs");
        expect(p1>=650 && idState(d1)=="alpha" && d1.value("playbackTrack").isString() && QFileInfo::exists(path),"real service persists a resumable snapshot while playing",QString("disk=%1 bytes=%2 replies=%3").arg(compact(d1).left(260)).arg(QFileInfo(path).size()).arg(replies()));
        pump(1900); QJsonObject d2=disk(); qint64 p2=qint(d2,"playbackPositionMs");
        expect(p2>p1+800 && p2<16000,"periodic low-frequency writer advances during uninterrupted playback",QString("first=%1 second=%2").arg(p1).arg(p2));
        request("host.setPreference",{{"key","resume-playback"},{"value","off"}}); wait.restart(); while(wait.elapsed()<1800 && disk().contains("playbackPositionMs")){pump(40);} QJsonObject off=disk();
        expect(!off.contains("playbackPositionMs") && !off.contains("playbackTrack") && !off.contains("playbackDurationMs") && idState(off)=="alpha","real service immediately overwrites old resume point when recording is turned off",compact(off).left(220));
        pump(360);
        request("host.setPreference",{{"key","resume-playback"},{"value","on"}}); wait.restart(); while(wait.elapsed()<1800 && qint(disk(),"playbackPositionMs")<=p2){pump(40);} QJsonObject again=disk(); qint64 resumed=qint(again,"playbackPositionMs");
        expect(resumed>p2+250 && resumed<18000,"real service re-enabled records live progress instead of restoring the cleared checkpoint",QString("cleared=%1 reopened=%2").arg(p2).arg(resumed));
        request("player.seek",{{"value",0.8}}); request("quit",{}); pump(600); QJsonObject last=disk(); qint64 finalPos=qint(last,"playbackPositionMs");
        expect(resumed>=0 && finalPos>23500 && finalPos<27500 && idState(last)=="alpha" && last.value("playbackTrack").isString(),"explicit service shutdown flushes the newest snapshot rather than an older queued position",QString("beforeSeek=%1 final=%2 state=%3").arg(resumed).arg(finalPos).arg(compact(last).left(220)));
        service.shutdown();
    } else { expect(false,"service integration could not run without listener and client"); }
    if (socket.state()!=QLocalSocket::UnconnectedState) socket.disconnectFromServer();
}

} // namespace

int main(int argc,char **argv) {
    if(qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))qputenv("QT_QPA_PLATFORM","offscreen");
    QGuiApplication app(argc,argv);
    QTemporaryDir portable; const QString resources=argc>1?QString::fromLocal8Bit(argv[1]):QString();
    if(!portable.isValid() || !QDir().mkpath(resources) || !AppStorage::initializePortable(portable.filePath("portable")).isEmpty()){qCritical("Issue 238 checks could not initialize portable storage");return 2;}
    checkSchemaAndHost();
    Generated generated;
    { Rig producer; generated=produceRig(producer); }
    qInfo().noquote() << "GEN_POSITION" << generated.pausedPosition << "DURATION" << generated.duration << "WIRE" << generated.raw.left(430);
    checkFourWayMatrix(generated);
    checkCorruption(generated);
    checkLifecycle();
    checkPendingRace(generated);
    const QString svcWav=portable.filePath("service-pulse.wav");
    if(TransitionTestTrack::writePulseTrack(svcWav,120)) checkService(resources,svcWav); else expect(false,"service fixture created");
    qInfo().noquote() << QString("Issue 238 playback resume checks: %1 passed, %2 failed").arg(passed).arg(failed);
    if(failed){qCritical().noquote()<<"FAILED NAMES: "+failedNames.join(" || ");return 1;} return 0;
}
