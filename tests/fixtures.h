#pragma once

// Sample replies from plex.tv and Plex Media Server.
// Kept apart from the test class because moc cannot parse raw string literals.

namespace Fixtures {
constexpr auto PinWaiting = R"({"id":123456,"code":"ABCD","product":"fooyin","trusted":false,"clientIdentifier":"x",
                "expiresIn":900,"createdAt":"2026-12-22T10:00:00Z","authToken":null})";
constexpr auto PinLinked = R"({"id":123456,"code":"ABCD","authToken":"tok-123"})";
constexpr auto PinError = R"({"errors":[{"code":1020,"message":"Resource not found"}]})";
constexpr auto Resources = R"([
            {"name":"Living Room TV","provides":"client,player","clientIdentifier":"tv1","connections":[]},
            {"name":"Friend","provides":"server","clientIdentifier":"f1","owned":false,"accessToken":"shared",
             "connections":[{"uri":"https://5-6-7-8.f1.plex.direct:32400","local":false,"relay":false}]},
            {"name":"Home","provides":"server,player","clientIdentifier":"abc123","owned":true,"accessToken":"own",
             "connections":[
                {"uri":"https://1-2-3-4.abc.plex.direct:8443","local":false,"relay":true},
                {"uri":"https://9-9-9-9.abc.plex.direct:32400","local":false,"relay":false},
                {"uri":"https://192-168-1-5.abc.plex.direct:32400","local":true,"relay":false}]}
        ])";
constexpr auto Sections = R"({"MediaContainer":{"size":3,"Directory":[
            {"key":"1","type":"movie","title":"Movies"},
            {"key":"4","type":"artist","title":"Music"},
            {"key":7,"type":"artist","title":"Vinyl Rips"}]}})";
constexpr auto Tracks = R"({"MediaContainer":{"size":2,"Metadata":[
            {"ratingKey":"901","key":"/library/metadata/901","parentRatingKey":"900","grandparentRatingKey":"800",
             "type":"track","title":"Intro","grandparentTitle":"Various Artists","parentTitle":"Sampler",
             "originalTitle":"Some Band","index":1,"parentIndex":2,"parentYear":1999,"duration":215000,
             "userRating":8.0,"addedAt":1700000000,
             "Genre":[{"tag":"Rock"},{"tag":"Indie"}],
             "Media":[{"id":1,"duration":215000,"bitrate":1012,"audioChannels":2,"audioCodec":"flac",
                       "container":"flac",
                       "Part":[{"id":5,"key":"/library/parts/5/1600000000/file.flac","size":27000000,
                                "container":"flac","file":"/music/01 Intro.flac"}]}]},
            {"ratingKey":"902","type":"track","title":"Outro","grandparentTitle":"Solo Artist",
             "parentTitle":"Album","index":2,"year":2004}]}})";
// A server that sends empty titles, with the album fields only on the container
constexpr auto BlankTitles = R"({"MediaContainer":{"size":1,"grandparentRatingKey":10893,"grandparentTitle":"Angerfist",
    "key":"10894","parentIndex":1,"parentTitle":"","parentYear":2015,"title1":"Angerfist","title2":"","viewGroup":"track",
    "Metadata":[{"ratingKey":"10895","type":"track","title":"","titleSort":"Game","grandparentTitle":"Angerfist",
                 "index":1,"Media":[{"Part":[{"key":"/library/parts/9891/1733793466/file.flac"}]}]}]}})";
} // namespace Fixtures
