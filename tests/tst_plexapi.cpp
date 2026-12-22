#include "core/plexapi.h"

#ifndef Q_MOC_RUN
#include "fixtures.h"
#endif

#include <QTest>
#include <QUrlQuery>

using namespace Qt::StringLiterals;

class TestPlexApi : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void pin()
    {
        const auto waiting = Plex::parsePin(
            Fixtures::PinWaiting);
        QVERIFY(waiting);
        QCOMPARE(waiting->id, 123456);
        QCOMPARE(waiting->code, u"ABCD"_s);
        QCOMPARE(waiting->expiresIn, 900);
        QVERIFY(waiting->authToken.isEmpty());

        const auto linked = Plex::parsePin(Fixtures::PinLinked);
        QVERIFY(linked);
        QCOMPARE(linked->authToken, u"tok-123"_s);

        QVERIFY(!Plex::parsePin(Fixtures::PinError));
        QVERIFY(!Plex::parsePin("not json"));
    }

    void servers()
    {
        const auto servers = Plex::parseServers(Fixtures::Resources);
        QCOMPARE(servers.size(), 2);
        // Own servers first
        QCOMPARE(servers[0].name, u"Home"_s);
        QCOMPARE(servers[0].machineId, u"abc123"_s);
        QCOMPARE(servers[0].accessToken, u"own"_s);
        QVERIFY(servers[0].owned);
        // Local, then remote, then relay
        QCOMPARE(servers[0].connections.size(), 3);
        QVERIFY(servers[0].connections[0].local);
        QCOMPARE(servers[0].connections[1].uri, u"https://9-9-9-9.abc.plex.direct:32400"_s);
        QVERIFY(servers[0].connections[2].relay);
        QCOMPARE(servers[1].name, u"Friend"_s);
    }

    void sections()
    {
        const auto sections = Plex::parseMusicSections(Fixtures::Sections);
        QCOMPARE(sections.size(), 2);
        QCOMPARE(sections[0].key, u"4"_s);
        QCOMPARE(sections[0].title, u"Music"_s);
        // Numeric keys are accepted too
        QCOMPARE(sections[1].key, u"7"_s);
    }

    void tracks()
    {
        const auto items = Plex::parseItems(Fixtures::Tracks);
        QCOMPARE(items.size(), 2);

        const Plex::Item& first = items[0];
        QVERIFY(first.isTrack());
        QCOMPARE(first.ratingKey, u"901"_s);
        QCOMPARE(first.parentRatingKey, u"900"_s);
        QCOMPARE(first.artist(), u"Some Band"_s);
        QCOMPARE(first.grandparentTitle, u"Various Artists"_s);
        QCOMPARE(first.index, 1);
        QCOMPARE(first.parentIndex, 2);
        QCOMPARE(first.year, 1999);
        QCOMPARE(first.duration, 215000);
        QCOMPARE(first.userRating, 8);
        QCOMPARE(first.genres, (QStringList{u"Rock"_s, u"Indie"_s}));
        QCOMPARE(first.partKey, u"/library/parts/5/1600000000/file.flac"_s);
        QCOMPARE(first.audioCodec, u"flac"_s);
        QCOMPARE(first.bitrate, 1012);
        QCOMPARE(first.channels, 2);
        QCOMPARE(first.size, 27000000);

        // No originalTitle: the album artist is the track artist
        QCOMPARE(items[1].artist(), u"Solo Artist"_s);
        QCOMPARE(items[1].year, 2004);
        QCOMPARE(items[1].userRating, -1);
        QVERIFY(items[1].partKey.isEmpty());
    }

    void blankTitlesAndContainerFields()
    {
        const auto items = Plex::parseItems(Fixtures::BlankTitles);
        QCOMPARE(items.size(), 1);
        QCOMPARE(items[0].title, u"Game"_s);
        QCOMPARE(items[0].grandparentTitle, u"Angerfist"_s);
        QCOMPARE(items[0].grandparentRatingKey, u"10893"_s);
        QCOMPARE(items[0].year, 2015);
    }

    void trackUrlRoundTrip()
    {
        Plex::Item item;
        item.type                 = u"track"_s;
        item.ratingKey            = u"901"_s;
        item.parentRatingKey      = u"900"_s;
        item.grandparentRatingKey = u"800"_s;
        item.partKey              = u"/library/parts/5/1600000000/file.flac"_s;

        const QString url = Plex::trackUrl(u"0a1b2c3d4e"_s, item);
        QCOMPARE(url, u"plex://0a1b2c3d4e/library/parts/5/1600000000/file.flac?track=901&album=900&artist=800"_s);

        const auto ref = Plex::parseTrackUrl(url);
        QVERIFY(ref);
        QCOMPARE(ref->machineId, u"0a1b2c3d4e"_s);
        QCOMPARE(ref->partKey, item.partKey);
        QCOMPARE(ref->ratingKey, u"901"_s);
        QCOMPARE(ref->albumKey, u"900"_s);
        QCOMPARE(ref->artistKey, u"800"_s);

        QVERIFY(Plex::trackUrl(u"m"_s, Plex::Item{}).isEmpty());
        QVERIFY(!Plex::parseTrackUrl(u"/music/file.flac"_s));
        QVERIFY(!Plex::parseTrackUrl(u"https://host/library/parts/5/1/file.flac"_s));
        QVERIFY(!Plex::parseTrackUrl(u"plex://m/library/metadata/5"_s));
    }

    void partKeysWithOddCharacters()
    {
        Plex::Item item;
        item.ratingKey = u"1"_s;
        item.partKey   = u"/library/parts/7/1/Bjo\u0308rk – Jo\u0301ga #1.mp3"_s;
        const auto ref = Plex::parseTrackUrl(Plex::trackUrl(u"m"_s, item));
        QVERIFY(ref);
        // Kept encoded, ready to append to a server address
        const QUrl stream = Plex::serverUrl(u"https://h:32400"_s, ref->partKey, u"tok"_s);
        QCOMPARE(stream.path(), item.partKey);
        QCOMPARE(QUrlQuery{stream}.queryItemValue(u"X-Plex-Token"_s), u"tok"_s);
    }

    void serverUrls()
    {
        const QUrl url = Plex::serverUrl(u"https://h.plex.direct:32400/"_s, u"/photo/:/transcode"_s, u"t0k"_s,
                                         {{u"width"_s, u"600"_s}, {u"url"_s, u"/library/metadata/9/thumb?a=1&b=2"_s}});
        QCOMPARE(url.host(), u"h.plex.direct"_s);
        QCOMPARE(url.path(), u"/photo/:/transcode"_s);
        const QUrlQuery query{url};
        QCOMPARE(query.queryItemValue(u"width"_s), u"600"_s);
        QCOMPARE(query.queryItemValue(u"url"_s, QUrl::FullyDecoded), u"/library/metadata/9/thumb?a=1&b=2"_s);
        QCOMPARE(query.queryItemValue(u"X-Plex-Token"_s), u"t0k"_s);

        // Paths that already have a query keep it
        const QUrl withQuery = Plex::serverUrl(u"http://h"_s, u"/library/sections/1/all?type=8"_s, u"t"_s);
        QCOMPARE(QUrlQuery{withQuery}.queryItemValue(u"type"_s), u"8"_s);
    }
};

QTEST_GUILESS_MAIN(TestPlexApi)
#include "tst_plexapi.moc"
