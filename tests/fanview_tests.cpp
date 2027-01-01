#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>

#include "backend.h"
#include "curve.h"
#include "graph.h"
#include "part.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

// A daemon that says what the tests tell it to.
class FakeDaemon {
public:
    explicit FakeDaemon(const QString &path) { m_server.listen(path); }

    // One case fan at 1000 RPM that follows the CPU, and the CPU at 70 °C.
    static QJsonObject state(double min = 25, double max = 80, bool fullSpeed = false) {
        const QJsonObject fan{{"name", "case"}, {"unit", "percent"}, {"rpm", 1000}, {"percent", 0},
                              {"min", min}, {"max", max}, {"default_min", 25}, {"default_max", 80},
                              {"limit_min", 0}, {"limit_max", 100}, {"follows", QJsonArray{"cpu"}},
                              {"led_by", QJsonValue::Null}, {"stuck", false}};
        const QJsonObject curve{{"low", 80}, {"high", 95}, {"average", 5}, {"hysteresis", 2.5}, {"exponent", 2}};
        const QJsonObject cpu{{"name", "cpu"}, {"temp", 71.5}, {"percent", 0}, {"error", QJsonValue::Null},
                              {"now", curve}, {"default", curve},
                              {"sensors", QJsonArray{QJsonObject{{"name", "a"}, {"temp", 65}},
                                                     QJsonObject{{"name", "b"}, {"temp", 70}}}}};
        return {{"version", "test"}, {"config", "/home/me/fans.toml"}, {"full_speed", fullSpeed}, {"notice", QJsonValue::Null},
                {"fans", QJsonArray{fan}}, {"curves", QJsonArray{cpu}}};
    }

    // The same with the processor at work.
    static QJsonObject busy(double percent, const QJsonArray &programs) {
        QJsonObject now = state();
        now["cpu"] = QJsonObject{{"percent", percent}, {"programs", programs}};
        return now;
    }
    static QJsonObject program(const QString &name, int processes, double percent) {
        return {{"name", name}, {"processes", processes}, {"percent", percent}};
    }

    bool greet() {
        if (!QTest::qWaitFor([&] { return m_server.hasPendingConnections(); }, 5000))
            return false;
        m_client = m_server.nextPendingConnection();
        send({{"state", state()}});
        return true;
    }
    void send(const QJsonObject &message) {
        m_client->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
        m_client->flush();
    }
    // The next command, waiting for it.
    const QJsonObject command() {
        if (!QTest::qWaitFor([&] { return m_client->canReadLine(); }, 3000))
            return {};
        return QJsonDocument::fromJson(m_client->readLine()).object();
    }
    bool quiet() const { return !m_client->canReadLine(); }
    void leave() {
        m_server.close();
        m_client->disconnectFromServer();
    }

private:
    QLocalServer m_server;
    QLocalSocket *m_client = nullptr;
};

} // namespace

class FanviewTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void peersAreThisUsersLinuxComputers() {
        const QByteArray status = R"({"Self": {"UserID": 7}, "Peer": {
            "a": {"DNSName": "tower.net.ts.net.", "UserID": 7, "OS": "linux", "Online": true},
            "b": {"DNSName": "attic.net.ts.net.", "UserID": 7, "OS": "linux", "Online": true},
            "c": {"DNSName": "phone.net.ts.net.", "UserID": 7, "OS": "android", "Online": true},
            "d": {"DNSName": "asleep.net.ts.net.", "UserID": 7, "OS": "linux", "Online": false},
            "e": {"DNSName": "friend.net.ts.net.", "UserID": 8, "OS": "linux", "Online": true}}})";
        QCOMPARE(Backend::readPeers(status), QStringList({"attic", "tower"}));
        QCOMPARE(Backend::readPeers("tailscale is stopped"), QStringList());
    }

    void computerShowsAndSetsItsFans() {
        QTemporaryDir dir;
        FakeDaemon daemon(dir.filePath("fans.sock"));
        Computer computer("tower", {dir.filePath("fans.sock"), {}});
        QCOMPARE(computer.trouble(), QString("connecting"));
        QVERIFY(daemon.greet());
        QTRY_COMPARE(computer.trouble(), QString());
        QCOMPARE(computer.parts().size(), 2);
        auto *fan = qobject_cast<Part *>(computer.parts()[0]);
        auto *cpu = qobject_cast<Part *>(computer.parts()[1]);
        QCOMPARE(fan->value(), 1000);
        QCOMPARE(cpu->value(), 70);
        QVERIFY(!fan->moved());

        // A range moves here at once, and what the daemon said before it knew
        // doesn't move it back.
        computer.setRange(fan, 40, 80);
        QCOMPARE(fan->low(), 40);
        QCOMPARE(daemon.command(), QJsonObject({{"fan", QJsonObject{{"name", "case"}, {"min", 40}, {"max", 80}}}}));
        daemon.send({{"state", FakeDaemon::state()}});
        QTRY_COMPARE(fan->samples().size(), 2);
        QCOMPARE(fan->low(), 40);
        daemon.send({{"done", true}});
        daemon.send({{"state", FakeDaemon::state(42)}});
        QTRY_COMPARE(fan->low(), 42);
        QVERIFY(fan->moved());

        // Many moves in a row become one command; the ends never meet.
        QTest::qWait(150);
        for (int low = 50; low <= 90; ++low)
            computer.setRange(fan, low, 80);
        QCOMPARE(fan->low(), 79);
        QCOMPARE(daemon.command()["fan"]["min"].toDouble(), 50);
        QCOMPARE(daemon.command()["fan"]["min"].toDouble(), 79);
        QTest::qWait(150);
        QVERIFY(daemon.quiet());

        // A refused one goes back to what the daemon has, and says why.
        daemon.send({{"done", true}});
        daemon.send({{"error", "fan case: no"}});
        daemon.send({{"state", FakeDaemon::state(50)}});
        QTRY_COMPARE(fan->low(), 50);
        QCOMPARE(computer.message(), QString("fan case: no"));

        // A temperature's whole curve goes out in each command.
        computer.setShape(cpu, 1.5, 8, 3);
        computer.setRange(cpu, 75, 95);
        QCOMPARE(daemon.command()["curve"]["exponent"].toDouble(), 1.5);
        QCOMPARE(daemon.command()["curve"].toObject(),
                 QJsonObject({{"name", "cpu"}, {"low", 75}, {"high", 95}, {"exponent", 1.5}, {"average", 8}, {"hysteresis", 3}}));
        QVERIFY(cpu->moved());
        QCOMPARE(cpu->percentAt(75), 0);
        QCOMPARE(cpu->percentAt(95), 100);
        QCOMPARE(qRound(cpu->percentAt(85)), 35);

        // What is wrong with the config file shows until it is put right.
        QJsonObject broken = FakeDaemon::state(50);
        broken["notice"] = "line 3: no";
        daemon.send({{"state", broken}});
        QTRY_COMPARE(computer.message(), QString("line 3: no"));
        daemon.send({{"state", FakeDaemon::state(50)}});
        QTRY_COMPARE(computer.message(), QString());

        computer.putBack(fan);
        QCOMPARE(fan->low(), 25);
        QCOMPARE(daemon.command(), QJsonObject({{"reset_fan", "case"}}));
        computer.setFullSpeed(true);
        QCOMPARE(daemon.command(), QJsonObject({{"full_speed", true}}));
        QVERIFY(computer.fullSpeed());

        // It comes back after the daemon was away, with the same parts.
        daemon.leave();
        QTRY_COMPARE(computer.trouble(), QString("stopped"));
        FakeDaemon next(dir.filePath("fans.sock"));
        QVERIFY(next.greet());
        QTRY_COMPARE(computer.trouble(), QString());
        QVERIFY(!computer.fullSpeed());
        QCOMPARE(computer.parts()[0], fan);
    }

    void cardFansSkipSpeedsTheyCannotHave() {
        QJsonObject state = FakeDaemon::state(0, 100)["fans"][0].toObject();
        state["lowest"] = 30;
        Part fan("fan", state);
        const auto move = [&](double low, double high) {
            Part::Numbers numbers = fan.numbers();
            numbers.range = {low, high};
            fan.setNumbers(numbers);
        };
        move(1, 100);
        QCOMPARE(fan.low(), 30);
        move(29, 100);
        QCOMPARE(fan.low(), 0);
        move(0, 10);
        QCOMPARE(fan.low(), 0);
        QCOMPARE(fan.high(), 31);
    }

    void computerTalksThroughACommand() {
        // What SSH does, with a program that answers like the other end.
        const QByteArray state = QJsonDocument(QJsonObject{{"state", FakeDaemon::state()}}).toJson(QJsonDocument::Compact);
        const QString script = QString("echo '%1'; read command; echo '{\"error\":\"heard it\"}'; exec cat").arg(QString(state));
        Computer computer("tower", {{}, {"bash", "-c", script}});
        QTRY_COMPARE(computer.parts().size(), 2);
        computer.setFullSpeed(true);
        QTRY_COMPARE(computer.message(), QString("heard it"));

        Computer stranger("attic", {{}, {"bash", "-c", "exit 127"}});
        QTRY_COMPARE(stranger.trouble(), QString("stopped"));
        QVERIFY(!stranger.known());
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        FakeDaemon daemon(dir.filePath("fans.sock"));
        Backend::Options options;
        options.socket = dir.filePath("fans.sock");
        options.peers.clear();
        Backend backend(options);
        qmlRegisterType<Curve>("Fanview", 1, 0, "Curve");
        qmlRegisterType<Graph>("Fanview", 1, 0, "Graph");

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Without the daemon it says so; with it, the first fan shows.
        auto *trouble = item(window->contentItem(), "trouble");
        QVERIFY(trouble->property("visible").toBool());
        QVERIFY(daemon.greet());
        QTRY_VERIFY(!trouble->property("visible").toBool());
        const auto text = [&](const char *name) { return item(window->contentItem(), name)->property("text").toString(); };
        QTRY_VERIFY(item(window->contentItem(), "reading"));
        QCOMPARE(text("reading"), QLocale().toString(1000) + " rpm");

        // What uses the processor shows once the daemon says it, which an older
        // one never does. What rounds to nothing stays out.
        auto *programs = item(window->contentItem(), "programs");
        QVERIFY(programs);
        QVERIFY(!programs->property("visible").toBool());
        daemon.send({{"state", FakeDaemon::busy(74.4, {FakeDaemon::program("rustc", 14, 62.6), FakeDaemon::program("ls", 1, 1.2),
                                                       FakeDaemon::program("idler", 1, 0.3)})}});
        QTRY_VERIFY(programs->property("visible").toBool());
        QCOMPARE(text("cpu"), QString("74%"));
        const auto program = [&](const char *row) { return item(item(programs, row), "name"); };
        QCOMPARE(program("program1")->property("text").toString(), QString("rustc"));
        QCOMPARE(program("program2")->property("text").toString(), QString("ls"));
        // A short name that follows a long one isn't cut.
        QVERIFY(!program("program2")->property("truncated").toBool());
        QVERIFY(!program("program3")->isVisible());
        daemon.send({{"state", FakeDaemon::busy(1, {})}});
        QTRY_VERIFY(!program("program1")->isVisible());
        daemon.send({{"state", FakeDaemon::state()}});
        QTRY_VERIFY(!programs->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(daemon.command()["fan"]["min"].toDouble(), 26);
        QTest::keyClick(window, Qt::Key_R);
        QCOMPARE(daemon.command()["reset_fan"].toString(), QString("case"));
        QTest::keyClick(window, Qt::Key_F);
        QCOMPARE(daemon.command()["full_speed"].toBool(), true);
        QVERIFY(item(window->contentItem(), "fullSpeed")->property("checked").toBool());

        const auto drag = [&](const std::function<QPoint()> &from, QPoint by) {
            QTest::mousePress(window, Qt::LeftButton, {}, from());
            const QPoint start = from();
            QTest::mouseMove(window, start + by / 2);
            QTest::mouseMove(window, start + by);
            QTest::mouseRelease(window, Qt::LeftButton, {}, start + by);
        };
        const auto middle = [](QQuickItem *item) {
            return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        };

        // Dragging an end of a fan's slider moves its range.
        auto *fan = qobject_cast<Part *>(backend.current()->parts()[0]);
        auto *cpu = qobject_cast<Part *>(backend.current()->parts()[1]);
        drag([&] {
            auto *range = item(window->contentItem(), "range");
            return middle(range->property("first").value<QObject *>()->property("handle").value<QQuickItem *>());
        }, {60, 0});
        QVERIFY(fan->low() > 30);
        QVERIFY(daemon.command()["fan"]["min"].toDouble() > 25);

        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(text("reading"), QString("70 °C"));
        QTest::qWait(150);
        while (!daemon.quiet())
            daemon.command();
        QTest::keyClick(window, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(daemon.command()["curve"]["high"].toDouble(), 94);
        QTest::keyClick(window, Qt::Key_Right, Qt::ControlModifier);
        QCOMPARE(daemon.command()["curve"]["exponent"].toDouble(), 2.1);
        QTest::keyClick(window, Qt::Key_A);
        QCOMPARE(daemon.command()["curve"]["average"].toDouble(), 6);
        QTest::keyClick(window, Qt::Key_S, Qt::ShiftModifier);
        QCOMPARE(daemon.command()["curve"]["hysteresis"].toDouble(), 2);
        QTest::mouseClick(window, Qt::LeftButton, {}, middle(item(item(window->contentItem(), "average"), "more")));
        QCOMPARE(daemon.command()["curve"]["average"].toDouble(), 7);

        // The points of its curve can be dragged, each on its own.
        const auto grip = [&](const char *name) { return [&, name] { return middle(item(window->contentItem(), name)); }; };
        drag(grip("gripLow"), {-60, -40});
        QVERIFY(cpu->low() < 78);
        QCOMPARE(cpu->high(), 94);
        QCOMPARE(cpu->exponent(), 2.1);
        const double low = cpu->low();
        drag(grip("gripHigh"), {20, 0});
        QVERIFY(cpu->high() > 94);
        QCOMPARE(cpu->low(), low);
        const double high = cpu->high();
        drag(grip("gripBend"), {0, -30});
        QVERIFY(cpu->exponent() < 2);
        QCOMPARE(cpu->low(), low);
        QCOMPARE(cpu->high(), high);

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(FanviewTests)
#include "fanview_tests.moc"
