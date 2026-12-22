/*
 * SPDX-FileCopyrightText: 2026 Khudoberdi
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

// Theme next to the program: the program sees it, it wins over the settings of the user, child processes do not get it.
#include "vbdprefix.h"
#include <KConfigGroup>
#include <KSharedConfig>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>

// A copy of this file, started from another prefix
static int probe()
{
    VbdPrefix::activate();
    const KConfigGroup icons = KSharedConfig::openConfig(QStringLiteral("kdeglobals"))->group(QStringLiteral("Icons"));
    const KConfigGroup kde = icons.config()->group(QStringLiteral("KDE"));
    const auto say = [](const char *name, const QString &value) {
        std::printf("%s=%s\n", name, qPrintable(value));
    };
    say("theme", icons.readEntry("Theme"));
    say("click", kde.readEntry("SingleClick"));
    say("effect", kde.readEntry("Effect"));
    say("writes", QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation));
    say("style", qEnvironmentVariable("QT_STYLE_OVERRIDE", QStringLiteral("unset")));
    say("platform", qEnvironmentVariable("QT_QPA_PLATFORMTHEME"));
    say("data", qEnvironmentVariable("XDG_DATA_DIRS"));
    std::fflush(stdout);
    QProcess child;
    child.setProcessChannelMode(QProcess::ForwardedChannels);
    child.start(QStringLiteral("env"), {});
    child.waitForFinished();
    // KIO and Konsole get the environment the same way
    say("copy", QProcessEnvironment::systemEnvironment().value(QStringLiteral("XDG_DATA_DIRS")));
    return 0;
}

class VbdPrefixTest : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    void write(const QString &name, const QByteArray &text)
    {
        const QString path = m_dir.filePath(name);
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(text);
    }
    QStringList run()
    {
        QProcess process;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), m_dir.filePath(QStringLiteral("user")));
        env.insert(QStringLiteral("XDG_CONFIG_DIRS"), QStringLiteral("/etc/xdg"));
        env.insert(QStringLiteral("XDG_DATA_DIRS"), QStringLiteral("/usr/share"));
        env.insert(QStringLiteral("QT_STYLE_OVERRIDE"), QStringLiteral("fusion"));
        env.remove(QStringLiteral("QT_QPA_PLATFORMTHEME"));
        env.remove(QStringLiteral("QT_PLUGIN_PATH"));
        process.setProcessEnvironment(env);
        process.start(m_dir.filePath(QStringLiteral("prefix/bin/dolphin")), {QStringLiteral("--probe")});
        process.waitForFinished();
        return QString::fromLocal8Bit(process.readAllStandardOutput()).split(QLatin1Char('\n'));
    }

private Q_SLOTS:
    void initTestCase()
    {
        write(QStringLiteral("prefix/share/applications/io.github.xudoyberdi0410.boringfiles.desktop"), "");
        write(QStringLiteral("user/kdeglobals"), "[Icons]\nTheme=user\n\n[KDE]\nSingleClick=true\n");
        QVERIFY(QDir().mkpath(m_dir.filePath(QStringLiteral("prefix/bin"))));
        QVERIFY(QFile::copy(QStringLiteral("/proc/self/exe"), m_dir.filePath(QStringLiteral("prefix/bin/dolphin"))));
    }
    void withoutTheme()
    {
        const QStringList out = run();
        QVERIFY(out.contains(QLatin1String("theme=user")));
        QVERIFY(out.contains(QLatin1String("style=fusion")));
        QVERIFY2(out.contains(QStringLiteral("data=%1:/usr/share").arg(m_dir.filePath(QStringLiteral("prefix/share")))), qPrintable(out.join(u'\n')));
    }
    void withTheme()
    {
        write(QStringLiteral("prefix/etc/xdg/kdeglobals"), "[Icons][$i]\nTheme=ours\n\n[KDE]\nSingleClick=false\nEffect[$i]=ours\n");
        const QStringList out = run();
        QVERIFY2(out.contains(QLatin1String("theme=ours")), qPrintable(out.join(u'\n')));
        QVERIFY(out.contains(QLatin1String("effect=ours")));
        QVERIFY(out.contains(QLatin1String("click=true"))); // not a part of the theme, up to the user
        QVERIFY(out.contains(QStringLiteral("writes=") + m_dir.filePath(QStringLiteral("user"))));
        QVERIFY(out.contains(QLatin1String("style=unset")));
        QVERIFY(out.contains(QLatin1String("platform=kde")));
        // child process
        QVERIFY(out.contains(QLatin1String("XDG_DATA_DIRS=/usr/share")));
        QVERIFY(out.contains(QLatin1String("XDG_CONFIG_DIRS=/etc/xdg")));
        QVERIFY(out.contains(QLatin1String("QT_STYLE_OVERRIDE=fusion")));
        QVERIFY(out.contains(QLatin1String("copy=/usr/share")));
        QVERIFY(out.filter(QStringLiteral("QT_QPA_PLATFORMTHEME")).isEmpty());
        QVERIFY(out.filter(QStringLiteral("QT_PLUGIN_PATH")).isEmpty());
    }
};

int main(int argc, char **argv)
{
    if (argc == 2 && !qstrcmp(argv[1], "--probe")) {
        QCoreApplication app(argc, argv);
        return probe();
    }
    QCoreApplication app(argc, argv);
    VbdPrefixTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "vbdprefixtest.moc"
