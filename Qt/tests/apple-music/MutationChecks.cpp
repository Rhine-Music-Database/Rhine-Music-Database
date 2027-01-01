#include "Mutation.h"
#include "PlaylistEdit.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTest>
#include <QTimer>

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            qCritical() << "Apple write" << __LINE__ << #condition;                                          \
            return false;                                                                                    \
        }                                                                                                    \
    } while (false)

namespace {
using namespace AppleMusic;
QJsonObject success(QJsonValue value = true) {
    return {{"code", 200}, {"value", value}};
}
const QJsonObject Failure{{"code", 503}, {"message", "offline"}};

struct Fixture {
    QObject owner;
    SourceMode mode = SourceMode::Web;
    QJsonObject result;
    QJsonArray calls;
    QStringList actions;
    QList<QJsonObject> responses;
    int receipts = 0;
    bool duplicate = false;
    void submit(const QString &route, QJsonObject values) {
        Mutation::run(
            &owner, mode, {route, values},
            [this](QString operation, QJsonArray args, Mutation::Reply reply) {
                calls.append(args);
                actions.append(operation == "mutate" ? args.first().toString() : operation);
                if (responses.isEmpty()) {
                    qFatal("unexpected command");
                }
                const auto response = responses.takeFirst();
                reply(response);
                if (duplicate) {
                    reply(response);
                }
            },
            [this](QJsonObject body) {
                ++receipts;
                result = body;
            });
    }
    bool run(const QString &route, QJsonObject values) {
        submit(route, values);
        return QTest::qWaitFor([&] { return receipts > 0; }, 4500) && receipts == 1 && responses.isEmpty();
    }
};
bool favorites() {
    const QJsonObject add{{"id", "22"}, {"like", true}, {"addToLibrary", true}, {"inLibrary", false}};
    for (auto mode : {SourceMode::Mac, SourceMode::IOS, SourceMode::Web}) {
        Fixture f;
        f.mode = mode;
        f.duplicate = true;
        f.responses = {success(), success(), success("subscribed")};
        CHECK(f.run("/like", add));
        CHECK(f.actions == QStringList({"setFavorite", "addLibrary", "subscriptionStatus"}));
        CHECK(f.calls.last().toArray() == QJsonArray({"song", "22"}));
        CHECK(f.result["value"].toObject()["state"] == "subscribed");
        Fixture inLibrary;
        inLibrary.mode = mode;
        auto existing = add;
        existing["inLibrary"] = true;
        inLibrary.responses = {success(), success("subscribed")};
        CHECK(inLibrary.run("/like", existing));
        CHECK(inLibrary.actions == QStringList({"setFavorite", "subscriptionStatus"}));

        Fixture remove;
        remove.mode = mode;
        remove.responses = {success()};
        if (mode != SourceMode::Web) {
            remove.responses.append(Failure);
        }
        remove.responses.append(success("not-subscribed"));
        CHECK(remove.run("/like",
                         {{"id", "22"}, {"like", false}, {"libraryId", "i.A"}, {"addToLibrary", true}}));
        CHECK(remove.result["value"].toObject()["state"] == "not-subscribed");
        CHECK(remove.actions.count("removeRating") == (mode == SourceMode::Web ? 1 : 2) &&
              remove.actions.count("addLibrary") == 0);
        if (mode != SourceMode::Web) {
            CHECK(remove.calls.at(1).toArray().at(1).toObject()["id"] == "library-i.A");
        }
    }

    Fixture absent;
    absent.mode = SourceMode::IOS;
    absent.responses = {success()};
    CHECK(absent.run("/like", {{"id", "library-i.x"}, {"like", false}}));
    CHECK(absent.actions == QStringList{"removeRating"} &&
          absent.result["value"].toObject()["state"] == "not-subscribed");

    Fixture pending;
    pending.duplicate = true;
    pending.responses = {success(), success("unknown"), success("not-subscribed"), success("unknown")};
    QElapsedTimer elapsed;
    elapsed.start();
    CHECK(pending.run("/album/sub", {{"id", "13"}, {"t", 1}}));
    CHECK(pending.actions ==
          QStringList({"setFavorite", "subscriptionStatus", "subscriptionStatus", "subscriptionStatus"}));
    CHECK(elapsed.elapsed() >= 2300 && pending.result["verification"] == "unconfirmed" &&
          pending.result["retryable"] == false);
    CHECK(pending.calls.at(1).toArray() == QJsonArray({"album", "13"}));

    Fixture partial;
    partial.responses = {success(), Failure};
    CHECK(partial.run("/like", add));
    CHECK(partial.actions == QStringList({"setFavorite", "addLibrary"}) &&
          partial.result["writeAttempted"] == true);
    Fixture denied;
    denied.responses = {success(), QJsonObject{{"code", 401}, {"authExpired", true}}};
    CHECK(denied.run("/playlist/subscribe", {{"id", "pl.1"}, {"t", 1}}));
    CHECK(denied.result["authExpired"] == true && denied.calls.size() == 2);
    Fixture artist;
    artist.responses = {success(), success("subscribed")};
    CHECK(artist.run("/artist/sub", {{"id", "11"}, {"t", 1}}));
    CHECK(artist.calls.last().toArray() == QJsonArray({"artist", "11"}));
    return true;
}

bool playlists() {
    const QJsonObject song{{"pid", "library-p.x"}, {"op", "add"}, {"tracks", "42"}, {"addToLibrary", true}};
    for (auto mode : {SourceMode::Mac, SourceMode::IOS, SourceMode::Web}) {
        Fixture uncertain;
        uncertain.mode = mode;
        uncertain.responses = {Failure};
        CHECK(uncertain.run("/playlist/tracks", song));
        CHECK(uncertain.actions == QStringList{"append"} && uncertain.result["code"] == 503);
        Fixture rejected;
        rejected.mode = mode;
        rejected.responses = {QJsonObject{{"code", 400}, {"rejected", true}}};
        if (mode == SourceMode::IOS) {
            rejected.responses.append({success(), success()});
        }
        CHECK(rejected.run("/playlist/tracks", song));
        if (mode == SourceMode::IOS) {
            CHECK(rejected.actions == QStringList({"append", "appendNative", "addLibrary"}) &&
                  rejected.result["value"].toObject()["applied"] == true);
        } else {
            CHECK(rejected.actions == QStringList{"append"} && rejected.result["code"] != 200);
        }
        Fixture library;
        auto imported = song;
        imported["tracks"] = "library-i.one";
        library.mode = mode;
        library.responses = {success()};
        CHECK(library.run("/playlist/tracks", imported) && library.actions == QStringList{"append"});

        Fixture create;
        create.mode = mode;
        create.responses = {success(QJsonObject{
            {"applied", true}, {"item", QJsonObject{{"id", "library-p.x"}, {"kind", "playlist"}}}})};
        CHECK(create.run("/playlist/create", {{"name", " Name "}}) && create.result["code"] == 200);
        CHECK(create.calls.first().toArray().at(1).toObject()["name"] == "Name");
        Fixture incomplete;
        incomplete.mode = mode;
        incomplete.responses = {success(QJsonObject{{"applied", true}})};
        CHECK(incomplete.run("/playlist/create", {{"name", "Name"}}) && incomplete.result["code"] != 200);
        CHECK(incomplete.actions.count("create") == 1);
    }
    Fixture rename;
    rename.mode = SourceMode::IOS;
    rename.responses = {success(QJsonObject{{"applied", true}, {"name", "New"}})};
    CHECK(rename.run("/playlist/name/update", {{"id", "library-p.x"}, {"name", "New"}}));
    CHECK(rename.actions == QStringList{"rename"} && rename.result["code"] == 200);
    const QList<QJsonArray> invalid{
        {"/playlist/create", QJsonObject{{"name", "  "}}},
        {"/playlist/delete", QJsonObject{}},
        {"/playlist/tracks", QJsonObject{{"pid", "library-p.x"}, {"op", "del"}, {"tracks", "22"}}},
        {"/playlist/tracks", QJsonObject{{"pid", "library-../y"}, {"op", "add"}, {"tracks", "22"}}},
        {"/playlist/name/update", QJsonObject{{"id", "library-p.x"}, {"name", "New"}}},
        {"/playlist/tracks/order", QJsonObject{{"pid", "library-p.x"},
                                               {"ids", QJsonArray{"1", "2"}},
                                               {"expected", QJsonArray{"2", "1"}}}},
        {"/like", QJsonObject{{"id", "test"}, {"like", true}}},
        {"/like", QJsonObject{{"id", "1"}}},
        {"/like", QJsonObject{{"id", "library-i.1"}, {"like", true}}},
        {"/album/sub", QJsonObject{{"id", "42"}, {"t", 0}}}};
    for (const auto &args : invalid) {
        Fixture f;
        CHECK(f.run(args.first().toString(), args.at(1).toObject()) && f.actions.isEmpty() &&
              f.result["code"] != 200);
    }
    return true;
}

bool editing() {
    // IDs are interned per snapshot. 1 and 2 are library rows, 3 is the catalog counterpart of 2.
    const RhinePlaylistEntry keep{1, 0, 0, 1, 0, 0, 0, 4, 4, 3, 1};
    const RhinePlaylistEntry linked{2, 0, 0, 2, 0, 0, 3, 5, 3, 4, 1};
    int32_t order[3]{};
    const auto edit = [&](RhinePlaylistEntry a, RhinePlaylistEntry b) {
        const RhinePlaylistEntry rows[]{a, b};
        return rhinePlaylistEdit(RhinePlaylistReorder, rows, 2, 0, 0, order) == nullptr;
    };
    CHECK(edit(keep, linked) && order[0] == 1 && order[1] == 0);
    for (auto field :
         {&RhinePlaylistEntry::nativeID, &RhinePlaylistEntry::remoteID, &RhinePlaylistEntry::song,
          &RhinePlaylistEntry::expected, &RhinePlaylistEntry::requested}) {
        auto row = linked;
        row.*field = 0;
        CHECK(!edit(keep, row));
    }
    auto copy = linked;
    copy.nativeItem = 1;
    CHECK(!edit(keep, copy));
    copy = linked;
    copy.requested = 3;
    CHECK(!edit(keep, copy));
    copy = linked;
    copy.requested = 7;
    CHECK(!edit(keep, copy));
    const RhinePlaylistEntry rows[]{keep, linked, keep};
    CHECK(!rhinePlaylistEdit(RhinePlaylistRemove, rows, 3, 3, 2, order) && order[0] == 0 && order[1] == 2);
    CHECK(rhinePlaylistEdit(RhinePlaylistRemove, rows, 3, 1, 0, order));
    CHECK(rhinePlaylistEdit(RhinePlaylistRemove, rows, 3, 9, 0, order));
    CHECK(rhinePlaylistEdit(RhinePlaylistRemove, rows, 3, 0, 0, order));
    CHECK(rhinePlaylistEdit(RhinePlaylistReorder, nullptr, 2, 0, 0, order));
    CHECK(rhinePlaylistEdit(RhinePlaylistReorder, rows, 1, 0, 0, order));
    CHECK(rhinePlaylistEdit(RhinePlaylistReorder, rows, 2, 0, 0, nullptr));
    return true;
}

bool cancelled() {
    Mutation::Reply late;
    int callbacks = 0;
    {
        QObject parent;
        Mutation::run(
            &parent, SourceMode::Web, {"/like", QJsonObject{{"id", "11"}, {"like", true}}},
            [&](auto, auto, auto done) { late = done; }, [&](auto) { ++callbacks; });
    }
    CHECK(bool(late));
    late(success());
    int calls = 0;
    {
        QObject parent;
        Mutation::run(
            &parent, SourceMode::Mac, {"/like", QJsonObject{{"id", "11"}, {"like", true}}},
            [&](auto, auto, auto done) {
                ++calls;
                done(success());
            },
            [&](auto) { ++callbacks; });
    }
    QTest::qWait(320);
    CHECK(calls == 1 && callbacks == 0);
    return true;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    return favorites() && playlists() && editing() && cancelled() ? 0 : 1;
}
