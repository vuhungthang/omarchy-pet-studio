#include "activity.h"
#include "agents.h"
#include "bridge.h"
#include "filepicker.h"
#include "hooks.h"
#include "hyprland.h"
#include "hyprlandwatcher.h"
#include "notifier.h"
#include "pet.h"

#include <LayerShellQt/Window>
#include <QCursor>
#include <QDesktopServices>
#include <QFontMetrics>
#include <QHoverEvent>
#include <QIcon>
#include <QImageIOHandler>
#include <QImageReader>
#include <QLinearGradient>
#include <QRadialGradient>
#include <QStyleHints>
#include <QMouseEvent>
#include <QTouchEvent>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QPainter>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickPaintedItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QProcessEnvironment>
#include <QUrl>
#include <QTimer>
#include <QThread>
#include <cstdio>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <memory>
#include <functional>
#include <cmath>
#include <algorithm>
#include <QScreen>

static QString currentThemeSlug();

class Sprite : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString bundle READ bundle WRITE setBundle NOTIFY bundleChanged)
    Q_PROPERTY(QString animation READ animation WRITE setAnimation NOTIFY animationChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(int badgeCount READ badgeCount WRITE setBadgeCount NOTIFY badgeChanged)
    Q_PROPERTY(QString badgeColor READ badgeColor WRITE setBadgeColor NOTIFY badgeChanged)
    Q_PROPERTY(bool badgeVisible READ badgeVisible WRITE setBadgeVisible NOTIFY badgeChanged)
    Q_PROPERTY(bool listening READ listening WRITE setListening NOTIFY listeningChanged)
public:
    explicit Sprite(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent)
    {
        timer.setSingleShot(true);
        connect(&timer, &QTimer::timeout, this, [this] {
            if (oneShot && column + 1 == pet.animations[index].durations.size()) {
                setAnimation(restingAnimation);
                return;
            }
            column = (column + 1) % pet.animations[index].durations.size();
            update();
            timer.start(pet.animations[index].durations[column]);
        });
    }

    QString bundle() const { return path; }
    QString animation() const { return state; }
    void setBundle(const QString &value)
    {
        if (path == value)
            return;
        path = value;
        timer.stop();
        pet = {};
        try {
            if (!path.isEmpty())
                pet = Pet::load(path);
        } catch (const std::exception &error) {
            qWarning("%s", error.what());
        }
        setAnimation(state);
        emit bundleChanged();
    }

    void setAnimation(const QString &value)
    {
        state = value;
        looking = false;
        oneShot = false;
        column = 0;
        timer.stop();
        if (!pet.sheet.isNull()) {
            index = pet.idle;
            for (int i = 0; i < pet.animations.size(); ++i)
                if (pet.animations[i].name == value)
                    index = i;
            if (!still)
                timer.start(pet.animations[index].durations.first());
        }
        update();
        emit animationChanged();
    }

    void setRestingAnimation(const QString &value, bool interrupt = false)
    {
        restingAnimation = value;
        if (dragging) {
            stateBeforeDrag = value;
            return;
        }
        if ((interrupt || !oneShot) && state != value)
            setAnimation(value);
    }

    void react(const QString &value)
    {
        if (still || dragging || pet.sheet.isNull())
            return;
        const bool exists = std::any_of(pet.animations.cbegin(), pet.animations.cend(),
                                        [&value](const Animation &animation) { return animation.name == value; });
        if (exists) {
            setAnimation(value);
            oneShot = true;
        }
    }

    bool reducedMotion() const { return still; }

    void setReducedMotion(bool value)
    {
        if (still == value)
            return;
        still = value;
        setAnimation(oneShot ? restingAnimation : state);
        emit reducedMotionChanged();
    }

    int badgeCount() const { return countBadge; }
    void setBadgeCount(int value)
    {
        if (countBadge == value)
            return;
        countBadge = value;
        update();
        emit badgeChanged();
    }

    QString badgeColor() const { return badgeTint; }
    void setBadgeColor(const QString &value)
    {
        if (badgeTint == value)
            return;
        badgeTint = value;
        update();
        emit badgeChanged();
    }

    bool badgeVisible() const { return showBadge; }
    void setBadgeVisible(bool value)
    {
        if (showBadge == value)
            return;
        showBadge = value;
        update();
        emit badgeChanged();
    }

    void wave()
    {
        react("waving");
    }

    bool listening() const { return listeningCue; }
    void setListening(bool value)
    {
        if (listeningCue == value)
            return;
        listeningCue = value;
        update();
        emit listeningChanged();
    }

    void hoverMoveEvent(QHoverEvent *event) override
    {
        if (!pointerOver) {
            pointerOver = true;
            emit hoverChanged(true);
        }
        const bool overBadge = showBadge && badgeHitRect().contains(event->position());
        if (badgeHovered != overBadge) {
            badgeHovered = overBadge;
            setCursor(overBadge ? Qt::PointingHandCursor : Qt::ArrowCursor);
            update();
        }
        if (overBadge) {
            if (looking)
                setAnimation({});
            return;
        }
        if (still || dragging || !pet.looks || oneShot || !state.isEmpty())
            return;
        const QPointF delta = event->position() - boundingRect().center();
        if (qAbs(delta.x()) + qAbs(delta.y()) < 12) {
            if (looking)
                setAnimation({});
            return;
        }
        constexpr double sector = 0.392699081698724;
        direction = (qRound(std::atan2(delta.x(), -delta.y()) / sector) + 16) % 16;
        looking = true;
        timer.stop();
        update();
    }

    void hoverLeaveEvent(QHoverEvent *) override
    {
        if (pointerOver) {
            pointerOver = false;
            emit hoverChanged(false);
        }
        if (badgeHovered) {
            badgeHovered = false;
            setCursor(Qt::ArrowCursor);
            update();
        }
        if (looking)
            setAnimation({});
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (touchId >= 0) {
            event->ignore();
            return;
        }
        if (event->button() == Qt::LeftButton) {
            if (showBadge && badgeHitRect().contains(event->position())) {
                emit trayRequested();
                return;
            }
            pressPosition = event->position();
            setKeepMouseGrab(true);
        } else if (event->button() == Qt::RightButton) {
            emit hideRequested();
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (keepMouseGrab() && (event->buttons() & Qt::LeftButton) && updateDrag(event->position()))
            emit dragMoved(pressPosition, event->position());
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || !keepMouseGrab())
            return;
        const bool wasDragging = dragging;
        mouseUngrabEvent();
        if (!wasDragging)
            wave();
    }

    void mouseUngrabEvent() override
    {
        if (!keepMouseGrab())
            return;
        setKeepMouseGrab(false);
        finishDrag();
    }

    void touchEvent(QTouchEvent *event) override
    {
        if (keepMouseGrab())
            return;
        if (event->type() == QEvent::TouchCancel) {
            touchUngrabEvent();
            return;
        }
        if (event->type() == QEvent::TouchBegin) {
            const auto &point = event->points().first();
            if (showBadge && badgeHitRect().contains(point.position())) {
                emit trayRequested();
                return;
            }
            touchId = point.id();
            pressPosition = point.position();
            setKeepTouchGrab(true);
        }
        const auto *point = event->pointById(touchId);
        if (!point)
            return;
        if (point->state() == QEventPoint::Released) {
            const bool wasDragging = dragging;
            touchUngrabEvent();
            if (!wasDragging)
                wave();
        } else if (point->state() == QEventPoint::Updated) {
            const bool firstMove = !dragging;
            if (updateDrag(point->position()))
                emit touchDragged(pressPosition, *point, firstMove);
        }
    }

    void touchUngrabEvent() override
    {
        if (touchId < 0)
            return;
        touchId = -1;
        setKeepTouchGrab(false);
        finishDrag();
    }

    void paint(QPainter *painter) override
    {
        if (pet.sheet.isNull())
            return;
        QSizeF size(Pet::cellWidth, Pet::cellHeight);
        size.scale(boundingRect().size(), Qt::KeepAspectRatio);
        QRectF target(QPointF(), size);
        target.moveCenter(boundingRect().center());

        if (listeningCue) {
            painter->setRenderHint(QPainter::Antialiasing, true);
            const QPointF center = target.center();
            const qreal haloRadius = qMin(target.width(), target.height()) * 0.48;
            QRadialGradient halo(center, haloRadius);
            halo.setColorAt(0.0, QColor(125, 211, 252, 52));
            halo.setColorAt(0.65, QColor(125, 211, 252, 22));
            halo.setColorAt(1.0, QColor(125, 211, 252, 0));
            painter->setPen(Qt::NoPen);
            painter->setBrush(halo);
            painter->drawEllipse(center, haloRadius, haloRadius);
        }

        const int row = looking ? 9 + direction / 8 : pet.animations[index].row;
        const int frame = looking ? direction % 8 : column;
        painter->drawImage(target, pet.sheet,
                           QRect(frame * Pet::cellWidth, row * Pet::cellHeight,
                                 Pet::cellWidth, Pet::cellHeight));

        if (listeningCue) {
            painter->setRenderHint(QPainter::Antialiasing, true);
            const qreal pillW = qBound<qreal>(30.0, boundingRect().width() * 0.22, 42.0);
            const qreal pillH = qBound<qreal>(14.0, boundingRect().width() * 0.10, 18.0);
            const QRectF pill((boundingRect().width() - pillW) * 0.5,
                              boundingRect().bottom() - pillH - 4.0,
                              pillW, pillH);
            const qreal pillRadius = pillH * 0.5;
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(0, 0, 0, 110));
            painter->drawRoundedRect(pill.adjusted(-1, 0, 1, 1.5), pillRadius + 1, pillRadius + 1);

            painter->setPen(QPen(QColor(QStringLiteral("#7dd3fc")), 1.2));
            painter->setBrush(QColor(17, 23, 19, 225));
            painter->drawRoundedRect(pill, pillRadius, pillRadius);

            const qreal innerH = pillH - 6.0;
            const qreal barW = qMax<qreal>(2.2, pillW * 0.085);
            const qreal gap = qMax<qreal>(2.6, pillW * 0.095);
            const qreal heights[3] = {innerH * 0.48, innerH * 0.85, innerH * 0.54};
            const qreal totalBarsW = barW * 3 + gap * 2;
            const qreal startX = pill.center().x() - totalBarsW * 0.5;
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(QStringLiteral("#7dd3fc")));
            for (int i = 0; i < 3; ++i) {
                const qreal h = qMax<qreal>(3.0, heights[i]);
                const QRectF bar(startX + i * (barW + gap),
                                 pill.center().y() - h * 0.5, barW, h);
                painter->drawRoundedRect(bar, barW * 0.5, barW * 0.5);
            }
        }

        if (!showBadge) {
            badgeRect = {};
            return;
        }
        painter->setRenderHint(QPainter::Antialiasing, true);
        QColor fill(badgeTint.isEmpty() ? QStringLiteral("#ffd60a") : badgeTint);
        if (badgeHovered)
            fill = fill.lighter(112);

        if (countBadge <= 0) {
            const qreal radius = qBound<qreal>(4.5, boundingRect().width() * 0.045, 6.5);
            const QPointF center(boundingRect().right() - radius - 3, boundingRect().top() + radius + 3);
            badgeRect = QRectF(center.x() - radius, center.y() - radius, radius * 2, radius * 2);
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(0, 0, 0, 95));
            painter->drawEllipse(center + QPointF(0, 1), radius + 1.5, radius + 1.5);
            painter->setPen(QPen(QColor("#111713"), 1.5));
            painter->setBrush(fill);
            painter->drawEllipse(center, radius, radius);
            return;
        }

        const qreal radius = qBound<qreal>(8.0, boundingRect().width() * 0.088, 13.0);
        const QString text = countBadge > 9 ? QStringLiteral("9+") : QString::number(countBadge);
        const qreal pillWidth = countBadge > 9 ? radius * 2.35 : radius * 2.0;
        const qreal pillHeight = radius * 2.0;
        badgeRect = QRectF(boundingRect().right() - pillWidth - 2, boundingRect().top() + 2,
                           pillWidth, pillHeight);

        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(0, 0, 0, 110));
        painter->drawRoundedRect(badgeRect.adjusted(-1, 0, 1, 2.5), radius + 1, radius + 1);

        painter->setPen(QPen(QColor("#111713"), 1.5));
        painter->setBrush(fill);
        painter->drawRoundedRect(badgeRect, radius, radius);

        const qreal luminance = 0.213 * fill.redF() + 0.715 * fill.greenF() + 0.072 * fill.blueF();
        painter->setPen(luminance > 0.52 ? QColor("#111713") : QColor("#ffffff"));
        QFont font = painter->font();
        font.setPixelSize(qRound(radius * (countBadge > 9 ? 0.92 : 1.12)));
        font.setBold(true);
        painter->setFont(font);
        painter->drawText(badgeRect, Qt::AlignCenter, text);
    }

signals:
    void bundleChanged();
    void animationChanged();
    void reducedMotionChanged();
    void badgeChanged();
    void hideRequested();
    void trayRequested();
    void hoverChanged(bool hovered);
    void listeningChanged();
    void dragMoved(QPointF grabOffset, QPointF pointerPosition);
    void touchDragged(QPointF grabOffset, const QEventPoint &point, bool firstMove);
    void dragFinished();

private:
    bool updateDrag(QPointF position)
    {
        if (!dragging) {
            if ((position - pressPosition).manhattanLength() < QGuiApplication::styleHints()->startDragDistance())
                return false;
            stateBeforeDrag = oneShot ? restingAnimation : state;
            dragging = true;
        }
        return true;
    }

    void finishDrag()
    {
        if (dragging) {
            dragging = false;
            setAnimation(stateBeforeDrag);
            emit dragFinished();
        }
    }

    QRectF badgeHitRect() const
    {
        return badgeRect.isEmpty() ? QRectF() : badgeRect.adjusted(-5, -5, 5, 5);
    }

    Pet pet;
    QString path;
    QString state;
    QString restingAnimation;
    QTimer timer;
    int index = 0;
    int column = 0;
    int direction = 0;
    bool looking = false;
    bool oneShot = false;
    bool still = false;
    bool dragging = false;
    int touchId = -1;
    QPointF pressPosition;
    QString stateBeforeDrag;
    int countBadge = 0;
    QString badgeTint = QStringLiteral("#ffd60a");
    bool showBadge = false;
    bool badgeHovered = false;
    bool pointerOver = false;
    bool listeningCue = false;
    QRectF badgeRect;
};

static QString runtimeSocket(const QString &name)
{
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return QDir(runtime).filePath(name);
}

static QString endpoint()
{
    return runtimeSocket(QStringLiteral("omarchy-pet-studio.sock"));
}

static QString overlayEndpoint()
{
    return runtimeSocket(QStringLiteral("omarchy-pet-studio-overlay.sock"));
}

static bool sendDaemon(const QJsonObject &message, QJsonObject *response = nullptr)
{
    QLocalSocket socket;
    socket.connectToServer(endpoint());
    if (socket.state() != QLocalSocket::ConnectedState && !socket.waitForConnected(180))
        return false;
    const auto line = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
    if (socket.write(line) != line.size())
        return false;
    if (socket.bytesToWrite() && !socket.waitForBytesWritten(300))
        return false;
    if (response) {
        if (!socket.canReadLine() && !socket.waitForReadyRead(500))
            return false;
        *response = QJsonDocument::fromJson(socket.readLine()).object();
    }
    return true;
}

static bool ensureDaemon(int waitMs = 1800)
{
    {
        QLocalSocket probe;
        probe.connectToServer(endpoint());
        if (probe.state() == QLocalSocket::ConnectedState || probe.waitForConnected(60))
            return true;
    }
    QProcess::startDetached(QStringLiteral("/bin/sh"),
                            {QStringLiteral("-c"),
                             QStringLiteral("exec \"$0\" \"$@\" </dev/null >/dev/null 2>&1"),
                             QCoreApplication::applicationFilePath(), QStringLiteral("daemon")});
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < waitMs) {
        QLocalSocket probe;
        probe.connectToServer(endpoint());
        if (probe.state() == QLocalSocket::ConnectedState || probe.waitForConnected(40))
            return true;
        QThread::msleep(30);
    }
    return false;
}

static bool postActivity(const QJsonObject &event)
{
    if (!ensureDaemon())
        return false;
    return sendDaemon(event);
}

static bool messageOverlay(const QByteArray &message)
{
    QLocalSocket socket;
    socket.connectToServer(overlayEndpoint());
    if (!socket.waitForConnected(150))
        return false;
    const auto line = message + '\n';
    if (socket.write(line) != line.size())
        return false;
    return socket.bytesToWrite() == 0 || socket.waitForBytesWritten(300);
}

static bool overlayRunning()
{
    QLocalSocket socket;
    socket.connectToServer(overlayEndpoint());
    return socket.state() == QLocalSocket::ConnectedState || socket.waitForConnected(80);
}

static QJsonObject readActivity()
{
    QJsonObject response;
    if (sendDaemon({{"queryActivity", true}}, &response) && !response.isEmpty())
        return response;
    ActivityStore store;
    store.load();
    return store.activityJson();
}


static QString currentBranch()
{
    QDir directory = QDir::current();
    for (int depth = 0; depth < 12; ++depth) {
        QString gitDir = directory.filePath(".git");
        if (QFileInfo(gitDir).isFile()) {
            QFile pointer(gitDir);
            if (pointer.open(QIODevice::ReadOnly)) {
                const auto line = QString::fromUtf8(pointer.read(1024)).trimmed();
                if (line.startsWith("gitdir:"))
                    gitDir = QDir(directory).filePath(line.mid(7).trimmed());
            }
        }
        if (QFileInfo(gitDir).isDir()) {
            QFile head(QDir(gitDir).filePath("HEAD"));
            if (head.open(QIODevice::ReadOnly)) {
                const auto value = QString::fromUtf8(head.read(512)).trimmed();
                if (value.startsWith("ref: refs/heads/"))
                    return value.mid(16);
                return value.left(12);
            }
        }
        if (!directory.cdUp())
            break;
    }
    return {};
}

static QJsonObject terminalContext()
{
    QJsonObject context;
    context["pid"] = static_cast<double>(::getppid());
    const auto tmux = qEnvironmentVariable("TMUX_PANE");
    if (!tmux.isEmpty())
        context["tmuxPane"] = tmux;
    const auto herdrTab = qEnvironmentVariable("HERDR_TAB_ID");
    if (!herdrTab.isEmpty())
        context["herdrTab"] = herdrTab;
    const auto herdrPane = qEnvironmentVariable("HERDR_PANE_ID");
    if (!herdrPane.isEmpty())
        context["herdrPane"] = herdrPane;
    const auto branch = currentBranch();
    if (!branch.isEmpty())
        context["branch"] = branch;
    const auto terminal = Hyprland::resolveWindow(::getppid());
    if (terminal.isValid()) {
        context["window"] = terminal.address;
        if (!terminal.workspace.isEmpty())
            context["workspace"] = terminal.workspace;
    } else {
        const auto workspace = Hyprland::activeWorkspace();
        if (!workspace.isEmpty())
            context["workspace"] = workspace;
    }
    return context;
}

static bool validUrl(QString *url)
{
    if (!url)
        return false;
    const auto trimmed = url->trimmed();
    if (!trimmed.startsWith("http://") && !trimmed.startsWith("https://"))
        return false;
    const QUrl parsed(trimmed);
    if (!parsed.isValid() || parsed.host().isEmpty())
        return false;
    *url = trimmed;
    return true;
}

static void focusPane(const ActivitySession &session)
{
    if (!session.tmuxPane.isEmpty()) {
        QProcess tmux;
        tmux.start(QStringLiteral("tmux"), {QStringLiteral("select-pane"),
                                            QStringLiteral("-t"), session.tmuxPane});
        tmux.waitForFinished(350);
    }
    if (session.herdrTab.isEmpty() && session.herdrPane.isEmpty())
        return;
    QProcess herdr;
    QStringList args;
    if (!session.herdrPane.isEmpty())
        args = {QStringLiteral("pane"), QStringLiteral("focus"), session.herdrPane};
    else
        args = {QStringLiteral("tab"), QStringLiteral("focus"), session.herdrTab};
    herdr.start(QStringLiteral("herdr"), args);
    herdr.waitForFinished(350);
}

static bool runHook(const QString &agent)
{
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly))
        return false;
    const auto payload = QJsonDocument::fromJson(input.read(16 * 1024 * 1024)).object();
    auto event = Hooks::parseHookPayload(agent, payload);
    if (event.isEmpty())
        return true;
    const auto context = terminalContext();
    for (auto it = context.begin(); it != context.end(); ++it)
        if (!event.contains(it.key()))
            event.insert(it.key(), it.value());
    return postActivity(event);
}

static QByteArray overlayMessage(const QString &path)
{
    return QJsonDocument(QJsonObject{{"bundle", QFileInfo(path).absoluteFilePath()}})
        .toJson(QJsonDocument::Compact);
}

struct OverlayPreferences {
    int width = 144;
    int corner = 3;
    bool reducedMotion = false;
    QPointF position{-1, -1};

    static OverlayPreferences read(const QSettings &settings)
    {
        return {qBound(72, settings.value("overlay/width", 144).toInt(), 240),
                qBound(0, settings.value("overlay/corner", 3).toInt(), 3),
                settings.value("overlay/reducedMotion", false).toBool(),
                settings.value("overlay/position", QPointF(-1, -1)).toPointF()};
    }

    void save(QSettings &settings) const
    {
        settings.setValue("overlay/width", width);
        settings.setValue("overlay/corner", corner);
        settings.setValue("overlay/reducedMotion", reducedMotion);
        settings.sync();
    }
};

class TrayController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY sessionsChanged)
    Q_PROPERTY(int unreadCount READ unreadCount NOTIFY sessionsChanged)
    Q_PROPERTY(bool hasReadSessions READ hasReadSessions NOTIFY sessionsChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY mutedChanged)
    Q_PROPERTY(bool systemDnd READ systemDnd NOTIFY dndChanged)
    Q_PROPERTY(bool trayOpen READ trayOpen NOTIFY trayOpenChanged)
    Q_PROPERTY(bool bubbleVisible READ bubbleVisible NOTIFY bubbleVisibleChanged)
    Q_PROPERTY(bool visible READ visible NOTIFY visibleChanged)
    Q_PROPERTY(QString bubbleTitle READ bubbleTitle NOTIFY bubbleChanged)
    Q_PROPERTY(QString bubbleColor READ bubbleColor NOTIFY bubbleChanged)
    Q_PROPERTY(QString accent READ accent NOTIFY accentChanged)
public:
    static constexpr int trayWidth = 372;
    static constexpr QSize toastSize{232, 40};

    explicit TrayController(QObject *parent = nullptr) : QObject(parent)
    {
        bubbleTimer.setSingleShot(true);
        bubbleTimer.setInterval(DesktopNotifier::toastDurationMs);
        connect(&bubbleTimer, &QTimer::timeout, this, &TrayController::dismissBubble);
    }

    QVariantList sessions() const { return activitySessions; }
    int unreadCount() const { return unread; }
    bool hasReadSessions() const
    {
        for (const auto &value : activitySessions) {
            const auto s = value.toMap();
            const auto st = s.value("state").toString();
            if (!s.value("unread").toBool()
                && (st == "ready" || st == "blocked" || st == "unknown"))
                return true;
        }
        return false;
    }
    bool muted() const { return isMuted; }
    bool systemDnd() const { return dndActive; }
    bool trayOpen() const { return open; }
    bool bubbleVisible() const { return bubbleShown; }
    bool visible() const { return open || bubbleShown; }
    QString bubbleTitle() const { return title; }
    QString bubbleColor() const { return bubbleTint; }
    QString accent() const { return themeAccent; }

    QSize preferredToastSize() const
    {
        QFont font;
        font.setPixelSize(13);
        font.setWeight(QFont::DemiBold);
        const int textWidth = QFontMetrics(font).horizontalAdvance(title);
        return {qBound(184, textWidth + 52, 296), toastSize.height()};
    }

    int preferredTrayHeight(int maxHeight = 440) const
    {
        if (activitySessions.isEmpty())
            return 178;
        // Header (40) + top/bottom margins (24) + list spacing + rows (64 each) + footer (34)
        const int count = qMin(activitySessions.size(), 5);
        const int content = 104 + count * 68;
        return qBound(178, content, qMax(178, maxHeight));
    }

    void apply(const QJsonObject &activity)
    {
        const auto nextAccent = readAccent();
        if (nextAccent != themeAccent) {
            themeAccent = nextAccent;
            emit accentChanged();
        }
        activitySessions = activity.value("sessions").toArray().toVariantList();
        unread = activity.value("unreadCount").toInt();
        isMuted = activity.value("muted").toBool();
        const bool nextDnd = activity.value("dnd").toBool();
        if (nextDnd != dndActive) {
            dndActive = nextDnd;
            emit dndChanged();
        }
        emit sessionsChanged();
        emit mutedChanged();

        QSet<QString> unreadNow;
        QVariantMap first;
        for (const auto &value : activitySessions) {
            const auto session = value.toMap();
            if (!session.value("unread").toBool())
                continue;
            unreadNow.insert(session.value("id").toString());
            if (first.isEmpty() && !previousUnread.contains(session.value("id").toString()))
                first = session;
        }
        if (!hasApplied) {
            hasApplied = true;
            previousUnread = unreadNow;
            return;
        }
        previousUnread = unreadNow;

        const auto cue = activity.value("cue").toObject();
        const auto cueAt = static_cast<qint64>(cue.value("at").toDouble());
        if (cueAt > 0 && cueAt != lastCueAt) {
            lastCueAt = cueAt;
            const auto age = QDateTime::currentMSecsSinceEpoch() - cueAt;
            if (age >= 0 && age < 4000 && !open && !suppressBubbles()) {
                bSessionId.clear();
                auto text = cue.value("text").toString();
                title = cue.value("title").toString();
                if (!text.isEmpty())
                    title += QStringLiteral(" · ") + text;
                bubbleTint = cue.value("tint").toString(QStringLiteral("#f59e0b"));
                bubbleShown = true;
                bubbleTimer.start();
                emit bubbleChanged();
                emit bubbleVisibleChanged();
                emit visibleChanged();
                return;
            }
        }

        if (bubbleShown && !bSessionId.isEmpty() && !unreadNow.contains(bSessionId))
            dismissBubble();
        if (first.isEmpty() || open || suppressBubbles())
            return;
        const auto state = first.value("state").toString();
        auto label = first.value("label").toString();
        if (label.isEmpty())
            label = first.value("agent").toString();
        bSessionId = first.value("id").toString();
        title = QStringLiteral("%1 · %2").arg(label, first.value("status").toString());
        bubbleTint = colorFor(state);
        bubbleShown = true;
        bubbleTimer.start();
        emit bubbleChanged();
        emit bubbleVisibleChanged();
        emit visibleChanged();
    }

    Q_INVOKABLE QString colorFor(const QString &state) const
    {
        if (state == "waiting")
            return QStringLiteral("#f59e0b");
        if (state == "blocked")
            return QStringLiteral("#ef4444");
        if (state == "ready")
            return QStringLiteral("#22c55e");
        if (state == "unknown")
            return QStringLiteral("#94a3b8");
        if (state == "review" || state == "running")
            return themeAccent;
        return QStringLiteral("#7d8b82");
    }

    Q_INVOKABLE void openTray()
    {
        bubbleTimer.stop();
        bubbleShown = false;
        open = true;
        emit bubbleVisibleChanged();
        emit trayOpenChanged();
        emit visibleChanged();
    }

    Q_INVOKABLE void closeTray()
    {
        if (!open)
            return;
        open = false;
        emit trayOpenChanged();
        emit visibleChanged();
    }

    Q_INVOKABLE void toggleTray()
    {
        if (open)
            closeTray();
        else
            openTray();
    }

    Q_INVOKABLE void dismissBubble()
    {
        bubbleTimer.stop();
        if (!bubbleShown)
            return;
        bubbleShown = false;
        emit bubbleVisibleChanged();
        if (!open)
            emit visibleChanged();
    }

    Q_INVOKABLE void focusBubble()
    {
        const auto id = bSessionId;
        dismissBubble();
        if (!id.isEmpty())
            sendDaemon({{"focus", id}, {"markRead", id}});
    }

    Q_INVOKABLE void focusSession(const QString &id)
    {
        if (id.isEmpty())
            return;
        sendDaemon({{"focus", id}, {"markRead", id}});
        closeTray();
    }

    Q_INVOKABLE void dismissSession(const QString &id)
    {
        if (id.isEmpty())
            return;
        sendDaemon({{"dismiss", id}});
    }

    Q_INVOKABLE void clearRead()
    {
        sendDaemon({{"clearRead", true}});
    }

    Q_INVOKABLE void toggleMute()
    {
        sendDaemon({{"mute", !isMuted}});
    }

    Q_INVOKABLE void refreshAccent()
    {
        const auto next = readAccent();
        if (next == themeAccent)
            return;
        themeAccent = next;
        emit accentChanged();
    }

signals:
    void sessionsChanged();
    void mutedChanged();
    void dndChanged();
    void trayOpenChanged();
    void bubbleVisibleChanged();
    void visibleChanged();
    void bubbleChanged();
    void accentChanged();

private:
    static bool suppressBubbles()
    {
        return !QSettings().value("notifications/showBubble", true).toBool() || systemDndActive();
    }

    static bool systemDndActive()
    {
        if (!QSettings().value("notifications/respectSystemDnd", true).toBool())
            return false;
        const auto state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
        QFile file(QDir(state.isEmpty() ? QDir::homePath() + "/.local/state" : state)
                       .filePath("omarchy/notifications/quiet.json"));
        if (!file.open(QIODevice::ReadOnly))
            return false;
        const auto object = QJsonDocument::fromJson(file.read(64 * 1024)).object();
        return object.value("dnd").toBool() || object.value("enabled").toBool();
    }

    static QString readAccent()
    {
        QFile colors(QDir::homePath() + "/.local/state/omarchy/current/theme/colors.toml");
        static const QRegularExpression pattern(
            QStringLiteral("^\\s*accent\\s*=\\s*\"(#[0-9a-fA-F]{6})\""),
            QRegularExpression::MultilineOption);
        if (colors.open(QIODevice::ReadOnly)) {
            const auto match = pattern.match(QString::fromUtf8(colors.readAll()));
            if (match.hasMatch())
                return match.captured(1);
        }
        return QStringLiteral("#ffd60a");
    }

    QVariantList activitySessions;
    QSet<QString> previousUnread;
    QTimer bubbleTimer;
    int unread = 0;
    bool isMuted = false;
    bool dndActive = false;
    bool open = false;
    bool bubbleShown = false;
    bool hasApplied = false;
    QString themeAccent = QStringLiteral("#ffd60a");
    QString title;
    QString bSessionId;
    QString bubbleTint = QStringLiteral("#f59e0b");
    qint64 lastCueAt = 0;
};

static bool showOverlay(const QString &path)
{
    if (path.isEmpty())
        throw std::runtime_error(QCoreApplication::translate("Studio", "Select or import a pet first.").toStdString());
    Pet::load(path);
    ensureDaemon();
    if (messageOverlay(overlayMessage(path)))
        return true;
    QProcess process;
    process.setProgram(QStringLiteral("/bin/sh"));
    process.setArguments({QStringLiteral("-c"),
                          QStringLiteral("exec \"$0\" \"$@\" </dev/null >/dev/null 2>&1"),
                          QCoreApplication::applicationFilePath(),
                          QStringLiteral("overlay"), path});
    auto environment = QProcessEnvironment::systemEnvironment();
    // The CLI itself runs headlessly. Its overlay needs the desktop platform.
    if (environment.value("QT_QPA_PLATFORM") == "offscreen")
        environment.remove("QT_QPA_PLATFORM");
    process.setProcessEnvironment(environment);
    return process.startDetached();
}

static QString expandHomePath(QString path)
{
    path = path.trimmed();
    if (path.startsWith("~/"))
        path.replace(0, 1, QDir::homePath());
    return path;
}

static QString removePetBundle(const QString &input)
{
    const auto path = expandHomePath(input);
    const auto name = Pet::remove(path);
    QSettings settings;
    const auto active = settings.value("active").toString();
    if (!active.isEmpty() && QDir::cleanPath(active) == QDir::cleanPath(path)) {
        settings.remove("active");
        settings.sync();
        messageOverlay("{\"hide\":true}");
    }
    return name;
}

static void focusActivitySession(ActivityStore &store, const QString &id)
{
    const auto session = store.session(id);
    if (session.id.isEmpty())
        return;
    auto window = session.window;
    if (window.isEmpty() && session.pid > 0)
        window = Hyprland::resolveWindow(session.pid).address;
    if (window.isEmpty()) {
        const auto needle = session.agent == "t3-code" ? QStringLiteral("T3Code") : session.label;
        window = Hyprland::findByClass(needle).address;
    }
    if (!window.isEmpty())
        Hyprland::focusWindow(window);
    focusPane(session);
    if (window.isEmpty() && session.action == "omarchy-agents") {
        QProcess::startDetached(QStringLiteral("omarchy-shell"),
                                {QStringLiteral("shell"), QStringLiteral("toggle"),
                                 QStringLiteral("omarchy.agents")});
    }
    if (window.isEmpty() && !session.url.isEmpty()) {
        QString url = session.url;
        if (validUrl(&url))
            QDesktopServices::openUrl(QUrl(url));
    }
    store.markRead(id);
}

static void writeSocket(QLocalSocket *socket, const QJsonObject &message)
{
    if (!socket || socket->state() != QLocalSocket::ConnectedState)
        return;
    socket->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
    socket->flush();
}

static int runDaemon()
{
    const auto stateDir = QFileInfo(ActivityStore::statePath()).absolutePath();
    QDir().mkpath(stateDir);
    QLockFile lock(stateDir + "/daemon.lock");
    if (!lock.tryLock(100))
        return 0;

    QLocalServer::removeServer(endpoint());
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server.listen(endpoint()))
        return 1;

    ActivityStore store;
    store.load();
    DesktopNotifier notifier(&store);
    GuiBridge bridge(&store);
    bridge.start();

    QList<QLocalSocket *> subscribers;
    const auto broadcast = [&] {
        for (auto *socket : std::as_const(subscribers))
            writeSocket(socket, {{"activity", store.activityJson()}});
    };
    QObject::connect(&store, &ActivityStore::changed, &server, broadcast);
    QObject::connect(&notifier, &DesktopNotifier::focusRequested, &server,
                     [&store](const QString &id) { focusActivitySession(store, id); });

    const auto markActiveRead = [&store, &notifier](const QString &active, const QString &activeClass) {
        if (store.unreadCount() == 0 || (active.isEmpty() && activeClass.isEmpty()))
            return;
        for (const auto &session : store.orderedSessions()) {
            if (!session.unread)
                continue;
            auto window = session.window;
            if (window.isEmpty() && session.pid > 0)
                window = Hyprland::resolveWindow(session.pid).address;
            if ((!window.isEmpty() && window == active)
                || (session.agent == "t3-code" && activeClass.contains("t3", Qt::CaseInsensitive))) {
                store.markRead(session.id);
                notifier.closeForSession(session.id);
            }
        }
    };

    HyprlandWatcher hyprWatcher;
    QObject::connect(&hyprWatcher, &HyprlandWatcher::activeWindowChanged, &server,
                     [&](const QString &address, const QString &className) {
                         markActiveRead(address, className);
                     });
    hyprWatcher.start();

    // A slow safety poll covers a Hyprland restart or an unavailable event socket.
    QTimer focusTimer;
    focusTimer.setInterval(5000);
    QObject::connect(&focusTimer, &QTimer::timeout, &server, [&] {
        if (store.unreadCount() == 0)
            return;
        const auto activeWindow = Hyprland::activeWindow();
        markActiveRead(activeWindow.value("address").toString(),
                       activeWindow.value("class").toString());
    });
    focusTimer.start();

    QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
        while (auto *socket = server.nextPendingConnection()) {
            socket->setReadBufferSize(65536);
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QLocalSocket::disconnected, &server,
                             [&subscribers, socket] { subscribers.removeAll(socket); });
            const auto readRequest = [&, socket] {
                while (socket->canReadLine()) {
                    const auto line = socket->readLine(65536);
                    if (line.size() >= 65536)
                        return;
                    const auto request = QJsonDocument::fromJson(line).object();
                    if (request.value("subscribe").toBool()) {
                        if (!subscribers.contains(socket))
                            subscribers.append(socket);
                        writeSocket(socket, {{"activity", store.activityJson()}});
                        continue;
                    }
                    if (request.value("queryActivity").toBool()) {
                        writeSocket(socket, store.activityJson());
                        socket->disconnectFromServer();
                        continue;
                    }
                    if (request.contains("session")) {
                        auto event = request;
                        if (event.value("window").toString().isEmpty()) {
                            const auto pid = static_cast<qint64>(event.value("pid").toDouble());
                            if (pid > 0) {
                                const auto window = Hyprland::resolveWindow(pid);
                                if (window.isValid()) {
                                    event["window"] = window.address;
                                    if (event.value("workspace").toString().isEmpty()
                                        && !window.workspace.isEmpty())
                                        event["workspace"] = window.workspace;
                                }
                            }
                        }
                        store.accept(event);
                    }
                    if (request.contains("markRead"))
                        store.markRead(request.value("markRead").toString());
                    if (request.contains("dismiss"))
                        store.dismiss(request.value("dismiss").toString());
                    if (request.value("clearRead").toBool())
                        store.clearRead();
                    if (request.contains("mute"))
                        store.setMuted(request.value("mute").toBool());
                    if (request.value("toggleMute").toBool())
                        store.setMuted(!store.muted());
                    if (request.contains("focus"))
                        focusActivitySession(store, request.value("focus").toString());
                    if (request.value("focusNext").toBool()) {
                        const auto target = store.topFocusTarget();
                        if (!target.id.isEmpty())
                            focusActivitySession(store, target.id);
                    }
                    if (request.contains("listening"))
                        store.setListening(request.value("listening").toBool());
                    if (request.value("stop").toBool()) {
                        const QJsonObject shutdown{{"shutdown", true}};
                        for (auto *subscriber : std::as_const(subscribers))
                            writeSocket(subscriber, shutdown);
                        QTimer::singleShot(0, &server, &QCoreApplication::quit);
                    }
                }
            };
            QObject::connect(socket, &QLocalSocket::readyRead, &server, readRequest);
            readRequest();
        }
    });

    return QGuiApplication::exec();
}

struct DecodedReference {
    QString resolvedPath;
    QByteArray format;
    QImageIOHandler::Transformations transformation = QImageIOHandler::TransformationNone;
    QImage image;
};

static bool loadReferenceImage(const QString &inputPath, DecodedReference *decoded, QString *error)
{
    constexpr qint64 maxReferenceBytes = 20 * 1024 * 1024;
    const auto expanded = expandHomePath(inputPath);
    if (expanded.isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("Studio", "Choose a reference image file.");
        return false;
    }
    const QFileInfo info(expanded);
    if (!info.exists() || !info.isFile()) {
        if (error)
            *error = QCoreApplication::translate("Studio", "Could not open the reference image file.");
        return false;
    }
    if (info.size() <= 0 || info.size() > maxReferenceBytes) {
        if (error)
            *error = QCoreApplication::translate("Studio", "The reference image is empty or exceeds the 20 MB size limit.");
        return false;
    }
    QImageReader reader(info.absoluteFilePath());
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    if (!reader.canRead()) {
        if (error)
            *error = QCoreApplication::translate("Studio", "Choose a valid PNG, JPEG, WebP, or GIF image.");
        return false;
    }
    const QByteArray format = reader.format().toLower();
    const auto transformation = reader.transformation();
    const QImage image = reader.read();
    if (image.isNull() || image.size().isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("Studio", "Choose a valid PNG, JPEG, WebP, or GIF image.");
        return false;
    }
    if (decoded) {
        decoded->resolvedPath = info.absoluteFilePath();
        decoded->format = format;
        decoded->transformation = transformation;
        decoded->image = image;
    }
    return true;
}

static bool validateReferenceImage(const QString &inputPath, QString *resolvedPath, QString *error)
{
    DecodedReference decoded;
    if (!loadReferenceImage(inputPath, &decoded, error))
        return false;
    if (resolvedPath)
        *resolvedPath = decoded.resolvedPath;
    return true;
}

static bool stageReferenceImage(const QString &inputPath, const QDir &workspace,
                                QString *stagedPath, QString *stagedName, QString *error)
{
    DecodedReference decoded;
    if (!loadReferenceImage(inputPath, &decoded, error))
        return false;

    QString extension;
    if (decoded.transformation == QImageIOHandler::TransformationNone) {
        if (decoded.format == "png" || decoded.format == "webp" || decoded.format == "gif")
            extension = QString::fromLatin1(decoded.format);
        else if (decoded.format == "jpeg" || decoded.format == "jpg")
            extension = QStringLiteral("jpg");
    }

    if (!extension.isEmpty()) {
        const QString name = QStringLiteral("reference.") + extension;
        const QString destination = workspace.filePath(name);
        if (!QFile::copy(decoded.resolvedPath, destination)) {
            if (error)
                *error = QCoreApplication::translate("Studio", "Could not copy the reference image into the workspace.");
            return false;
        }
        if (stagedPath)
            *stagedPath = destination;
        if (stagedName)
            *stagedName = name;
        return true;
    }

    const QString name = QStringLiteral("reference.png");
    const QString destination = workspace.filePath(name);
    if (!decoded.image.save(destination, "PNG")) {
        if (error)
            *error = QCoreApplication::translate("Studio", "Could not prepare the reference image for the agent.");
        return false;
    }
    if (stagedPath)
        *stagedPath = destination;
    if (stagedName)
        *stagedName = name;
    return true;
}

class Studio : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList pets READ pets NOTIFY petsChanged)
    Q_PROPERTY(QVariantList agents READ agents NOTIFY agentsChanged)
    Q_PROPERTY(bool loadingModels READ loadingModels NOTIFY loadingModelsChanged)
    Q_PROPERTY(QString active READ active NOTIFY activeChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString accent READ accent NOTIFY accentChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QVariantMap generation READ generation NOTIFY generationChanged)
    Q_PROPERTY(bool overlayVisible READ overlayVisible NOTIFY overlayVisibleChanged)
    Q_PROPERTY(bool choosingImport READ choosingImport NOTIFY choosingImportChanged)
    Q_PROPERTY(bool choosingReference READ choosingReference NOTIFY choosingReferenceChanged)
    Q_PROPERTY(QString referenceImage READ referenceImage NOTIFY referenceImageChanged)
    Q_PROPERTY(QString referenceImageName READ referenceImageName NOTIFY referenceImageChanged)
    Q_PROPERTY(QUrl referenceImageUrl READ referenceImageUrl NOTIFY referenceImageChanged)
    Q_PROPERTY(QString referenceImageError READ referenceImageError NOTIFY referenceImageErrorChanged)
    Q_PROPERTY(int petWidth READ petWidth NOTIFY preferencesChanged)
    Q_PROPERTY(int petCorner READ petCorner NOTIFY preferencesChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY preferencesChanged)
    Q_PROPERTY(QVariantList hookAgents READ hookAgents NOTIFY hooksChanged)
    Q_PROPERTY(QString omarchyAgent READ omarchyAgent NOTIFY hooksChanged)
    Q_PROPERTY(QString omarchyAgentLabel READ omarchyAgentLabel NOTIFY hooksChanged)
    Q_PROPERTY(bool omarchyAgentConnected READ omarchyAgentConnected NOTIFY hooksChanged)
    Q_PROPERTY(QVariantMap notificationSettings READ notificationSettings NOTIFY notificationSettingsChanged)
    Q_PROPERTY(QVariantList activitySessions READ activitySessions NOTIFY activityChanged)
    Q_PROPERTY(int activityUnread READ activityUnread NOTIFY activityChanged)
    Q_PROPERTY(bool activityMuted READ activityMuted NOTIFY activityChanged)
    Q_PROPERTY(QString currentTheme READ currentTheme NOTIFY themePetChanged)
    Q_PROPERTY(QString themePet READ themePet NOTIFY themePetChanged)
    Q_PROPERTY(QVariantMap omarchyHooks READ omarchyHooks NOTIFY omarchyHooksChanged)
    Q_PROPERTY(bool shellIntegration READ shellIntegration NOTIFY omarchyHooksChanged)
public:
    Studio()
    {
        preferences = OverlayPreferences::read(settings);
        selected = settings.value("active").toString();
        if (!QFileInfo::exists(selected))
            selected.clear();
        refresh();
        refreshHooks();
        connect(&activityTimer, &QTimer::timeout, this, &Studio::pollActivity);
        activityTimer.setInterval(1200);
        activityTimer.start();
        pollActivity();
        connect(&filePicker, &FilePicker::busyChanged, this, &Studio::choosingImportChanged);
        connect(&filePicker, &FilePicker::chosen, this, [this](const QUrl &url) {
            emit importSelectionFinished(tryImportPath(url.toLocalFile()));
        });
        connect(&filePicker, &FilePicker::failed, this, [this](const QString &message) {
            setStatus(message);
            emit importSelectionFinished(false);
        });
        connect(&referencePicker, &FilePicker::busyChanged, this, &Studio::choosingReferenceChanged);
        connect(&referencePicker, &FilePicker::chosen, this, [this](const QUrl &url) {
            setReferenceImage(url.toLocalFile());
        });
        connect(&referencePicker, &FilePicker::failed, this, [this](const QString &message) {
            setReferenceImageError(message);
        });
        generator.setChildProcessModifier([] { setpgid(0, 0); });
        // Codex reads piped stdin before running, even when the brief is passed as an argument.
        generator.setStandardInputFile(QProcess::nullDevice());
        modelLoader.setStandardInputFile(QProcess::nullDevice());
        modelLoader.setProcessChannelMode(QProcess::MergedChannels);
        modelLoaderTimeout.setSingleShot(true);
        modelLoaderTimeout.setInterval(4500);
        connect(&modelLoaderTimeout, &QTimer::timeout, this, [this] {
            if (modelLoader.state() != QProcess::NotRunning)
                modelLoader.kill();
        });
        connect(&modelLoader, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
            modelLoaderTimeout.stop();
            const auto agentId = loadingModelsForId;
            loadingModelsForId.clear();
            const auto output = QString::fromUtf8(modelLoader.readAll());
            if (!agentId.isEmpty() && code == 0 && exit == QProcess::NormalExit) {
                const auto parsed = parseModelListOutput(agentId, output);
                auto list = discoveredModels.value(agentId);
                for (const auto &model : parsed)
                    if (!list.contains(model))
                        list.append(model);
                discoveredModels.insert(agentId, list);
                loadedModelCommands.insert(agentId);
                emit modelSuggestionsChanged(agentId);
            }
            emit loadingModelsChanged();
        });
        connect(&modelLoader, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            modelLoaderTimeout.stop();
            loadingModelsForId.clear();
            emit loadingModelsChanged();
        });
        themeTimer.setInterval(1500);
        connect(&themeTimer, &QTimer::timeout, this, &Studio::readTheme);
        readTheme();
        themeTimer.start();

        connect(&generationTimer, &QTimer::timeout, this, &Studio::updateGeneration);
        connect(&generator, &QProcess::started, this, [this] {
            if (cancelled)
                stopAgent();
            else
                setGenerationPhase("working");
        });
        connect(&generator, &QProcess::readyReadStandardOutput, this, &Studio::readAgentLog);
        connect(&generator, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                finishGeneration(cancelled ? "cancelled" : "failed",
                                 cancelled ? tr("Generation cancelled.")
                                           : tr("Could not start the agent. %1").arg(generator.errorString()));
        });
        connect(&generator, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
            readAgentLog();
            if (cancelled) {
                finishGeneration("cancelled", tr("Generation cancelled."));
            } else if (code == 0 && exit == QProcess::NormalExit) {
                setGenerationPhase("checking");
                QTimer::singleShot(0, this, [this] {
                    try {
                        importPath(work->filePath("pet.json"));
                        finishGeneration("done", notice);
                    } catch (const std::exception &error) {
                        finishGeneration("failed", tr("Agent output failed validation. %1")
                                             .arg(QString::fromUtf8(error.what())));
                    }
                });
            } else {
                finishGeneration("failed", tr("The agent exited with code %1. %2").arg(code).arg(agentLog().right(1200)));
            }
        });
    }

    ~Studio() override
    {
        if (modelLoader.state() != QProcess::NotRunning) {
            modelLoader.disconnect(this);
            modelLoader.kill();
            modelLoader.waitForFinished(500);
        }
        if (generator.state() != QProcess::NotRunning) {
            generator.disconnect(this);
            stopAgent();
            generator.waitForFinished(1000);
        }
    }

    QVariantList pets() const { return entries; }
    QVariantList agents() const { return generationAgentOptions(availableAgents, savedAgentModels()); }
    bool loadingModels() const { return !loadingModelsForId.isEmpty(); }
    QVariantList hookAgents() const { return hookStatuses; }
    QString omarchyAgent() const { return defaultAgent; }
    QString omarchyAgentLabel() const { return Hooks::agentLabel(defaultAgent); }
    bool omarchyAgentConnected() const
    {
        if (defaultAgent.isEmpty())
            return false;
        for (const auto &value : hookStatuses) {
            const auto status = value.toMap();
            if (status.value("id").toString() == defaultAgent)
                return status.value("installed").toBool();
        }
        return false;
    }
    QVariantMap notificationSettings() const
    {
        return {
            {"mode", settings.value("notifications/mode", 0).toInt()},
            {"notifyWaiting", settings.value("notifications/notifyWaiting", true).toBool()},
            {"notifyReady", settings.value("notifications/notifyReady", true).toBool()},
            {"notifyBlocked", settings.value("notifications/notifyBlocked", true).toBool()},
            {"showBubble", settings.value("notifications/showBubble", true).toBool()},
            {"playSound", settings.value("notifications/sound", false).toBool()},
            {"watchDesktopApps", settings.value("notifications/watchDesktopApps", true).toBool()},
            {"keepTracking", settings.value("notifications/keepTracking", true).toBool()},
            {"notifyUnknown", settings.value("notifications/notifyUnknown", true).toBool()},
            {"respectSystemDnd", settings.value("notifications/respectSystemDnd", true).toBool()},
            {"hideOnFullscreen", settings.value("overlay/hideOnFullscreen", true).toBool()},
            {"hideOnScreenRecord", settings.value("overlay/hideOnScreenRecord", true).toBool()},
            {"hideOnCapture", settings.value("overlay/hideOnCapture", true).toBool()},
            {"followActiveMonitor", settings.value("overlay/followActiveMonitor", true).toBool()},
            {"hoverBehavior", settings.value("overlay/hoverBehavior", QStringLiteral("normal")).toString()},
            {"watchLocalModels", settings.value("workflows/watchLocalModels", true).toBool()},
            {"watchAgentQuotas", settings.value("workflows/watchAgentQuotas", true).toBool()},
            {"quotaThreshold", settings.value("workflows/quotaThreshold", 90).toInt()},
            {"reactToReminders", settings.value("workflows/reactToReminders", false).toBool()},
            {"showDictationCue", settings.value("workflows/showDictationCue", false).toBool()},
        };
    }

    QString currentTheme() const { return currentThemeSlug(); }
    QString themePet() const
    {
        const auto theme = currentThemeSlug();
        return theme.isEmpty() ? QString() : settings.value("overlay/themePets/" + theme).toString();
    }
    QVariantMap omarchyHooks() const
    {
        QVariantMap result;
        for (const auto &event : Hooks::omarchyHookEvents())
            result.insert(event, Hooks::omarchyHookInstalled(event));
        return result;
    }
    bool shellIntegration() const { return Hooks::shellIntegrationInstalled(); }

    Q_INVOKABLE void setThemePet(const QString &path)
    {
        const auto theme = currentThemeSlug();
        if (theme.isEmpty())
            return;
        if (path.isEmpty() || !QFileInfo::exists(path))
            settings.remove("overlay/themePets/" + theme);
        else
            settings.setValue("overlay/themePets/" + theme, QFileInfo(path).absoluteFilePath());
        settings.sync();
        emit themePetChanged();
    }

    Q_INVOKABLE void setOmarchyHook(const QString &event, bool enabled)
    {
        QString error;
        const bool ok = enabled ? Hooks::installOmarchyHook(event, &error)
                                : Hooks::uninstallOmarchyHook(event, &error);
        setStatus(ok ? tr("Updated %1 Omarchy hook.").arg(event) : error);
        emit omarchyHooksChanged();
    }

    Q_INVOKABLE void setShellIntegration(bool enabled)
    {
        QString error;
        const bool ok = enabled ? Hooks::installShellIntegration(&error)
                                : Hooks::uninstallShellIntegration(&error);
        setStatus(ok ? (enabled ? tr("Tracking long terminal commands.")
                                : tr("Stopped tracking long terminal commands."))
                     : error);
        emit omarchyHooksChanged();
    }
    QVariantList activitySessions() const { return activityList; }
    int activityUnread() const { return activityUnreadCount; }
    bool activityMuted() const { return activityMutedValue; }

    Q_INVOKABLE void refreshHooks()
    {
        hookStatuses.clear();
        for (const auto &status : Hooks::statuses())
            hookStatuses.append(status.toVariant());
        defaultAgent = Hooks::omarchyDefaultAgent();
        emit hooksChanged();
    }

    Q_INVOKABLE void connectAgent(const QString &agentId)
    {
        QString error;
        if (!Hooks::install(agentId, &error)) {
            setStatus(error.isEmpty() ? tr("Could not connect %1.").arg(agentId) : error);
            return;
        }
        ensureDaemon();
        setStatus(tr("Connected %1 notifications.").arg(Hooks::agentLabel(agentId)));
        refreshHooks();
    }

    Q_INVOKABLE void connectAllAgents()
    {
        int connected = 0;
        QString firstError;
        for (const auto &status : Hooks::statuses()) {
            if (!status.detected || !status.installable || status.installed)
                continue;
            QString error;
            if (Hooks::install(status.id, &error))
                ++connected;
            else if (firstError.isEmpty())
                firstError = error;
        }
        if (connected > 0) {
            ensureDaemon();
            setStatus(tr("Connected %1 detected agent(s).").arg(connected));
        } else if (!firstError.isEmpty()) {
            setStatus(firstError);
        }
        refreshHooks();
    }

    Q_INVOKABLE void disconnectAgent(const QString &agentId)
    {
        QString error;
        if (!Hooks::uninstall(agentId, &error)) {
            setStatus(error.isEmpty() ? tr("Could not disconnect %1.").arg(agentId) : error);
            return;
        }
        setStatus(tr("Disconnected %1 notifications.").arg(Hooks::agentLabel(agentId)));
        refreshHooks();
    }

    Q_INVOKABLE void setNotificationSetting(const QString &key, const QVariant &value)
    {
        static const QSet<QString> keys{
            "mode", "notifyWaiting", "notifyReady", "notifyBlocked", "showBubble",
            "playSound", "watchDesktopApps", "keepTracking", "notifyUnknown",
            "respectSystemDnd", "hideOnFullscreen", "hideOnScreenRecord", "hideOnCapture",
            "followActiveMonitor", "hoverBehavior", "watchLocalModels", "watchAgentQuotas",
            "quotaThreshold", "reactToReminders", "showDictationCue",
        };
        if (!keys.contains(key))
            return;
        static const QHash<QString, QString> overlayKeys{
            {"hideOnFullscreen", "overlay/hideOnFullscreen"},
            {"hideOnScreenRecord", "overlay/hideOnScreenRecord"},
            {"hideOnCapture", "overlay/hideOnCapture"},
            {"followActiveMonitor", "overlay/followActiveMonitor"},
            {"hoverBehavior", "overlay/hoverBehavior"},
        };
        static const QHash<QString, QString> workflowKeys{
            {"watchLocalModels", "workflows/watchLocalModels"},
            {"watchAgentQuotas", "workflows/watchAgentQuotas"},
            {"quotaThreshold", "workflows/quotaThreshold"},
            {"reactToReminders", "workflows/reactToReminders"},
            {"showDictationCue", "workflows/showDictationCue"},
        };
        const auto stored = key == "playSound" ? "sound" : key;
        if (overlayKeys.contains(key)) {
            const auto path = overlayKeys.value(key);
            if (key == "hoverBehavior") {
                const auto behavior = value.toString();
                if (behavior != "normal" && behavior != "fade" && behavior != "dodge")
                    return;
                settings.setValue(path, behavior);
            } else {
                settings.setValue(path, value.toBool());
            }
        } else if (workflowKeys.contains(key)) {
            const auto path = workflowKeys.value(key);
            if (key == "quotaThreshold")
                settings.setValue(path, qBound(1, value.toInt(), 100));
            else
                settings.setValue(path, value.toBool());
        } else if (key == "mode") {
            settings.setValue("notifications/mode", qBound(0, value.toInt(), 2));
        } else {
            settings.setValue("notifications/" + stored, value.toBool());
        }
        settings.sync();
        emit notificationSettingsChanged();
        sendDaemon({{"reloadSettings", true}});
        if (overlayKeys.contains(key) || key == "showBubble")
            messageOverlay("{\"preferences\":true}");
        if (key == "keepTracking")
            messageOverlay(QJsonDocument(QJsonObject{{"tracking", value.toBool()}})
                               .toJson(QJsonDocument::Compact));
    }

    Q_INVOKABLE void focusActivity(const QString &id)
    {
        if (!id.isEmpty())
            sendDaemon({{"focus", id}, {"markRead", id}});
    }

    Q_INVOKABLE void dismissActivity(const QString &id)
    {
        if (!id.isEmpty())
            sendDaemon({{"dismiss", id}});
    }

    Q_INVOKABLE void clearReadActivity()
    {
        sendDaemon({{"clearRead", true}});
    }

    Q_INVOKABLE void toggleActivityMute()
    {
        sendDaemon({{"mute", !activityMutedValue}});
    }


    Q_INVOKABLE void refreshAgents()
    {
        availableAgents = generationAgents();
        emit agentsChanged();
    }

    Q_INVOKABLE QString agentModel(const QString &agentId) const
    {
        if (agentId.isEmpty())
            return {};
        return sanitizeModelName(settings.value("generation/models/" + agentId).toString());
    }

    Q_INVOKABLE void setAgentModel(const QString &agentId, const QString &model)
    {
        if (agentId.isEmpty())
            return;
        const auto clean = sanitizeModelName(model);
        const auto key = QStringLiteral("generation/models/") + agentId;
        if (clean.isEmpty())
            settings.remove(key);
        else
            settings.setValue(key, clean);
        settings.sync();
        emit agentsChanged();
        emit modelSuggestionsChanged(agentId);
    }

    Q_INVOKABLE QStringList modelSuggestions(const QString &agentId) const
    {
        QStringList result;
        const auto current = agentModel(agentId);
        if (!current.isEmpty())
            result.append(current);
        const auto it = std::find_if(availableAgents.cbegin(), availableAgents.cend(),
                                     [&agentId](const GenerationAgent &item) { return item.id == agentId; });
        if (it != availableAgents.cend()) {
            for (const auto &cached : cachedAgentModels(*it))
                if (!result.contains(cached))
                    result.append(cached);
        }
        for (const auto &model : discoveredModels.value(agentId))
            if (!result.contains(model))
                result.append(model);
        return result;
    }

    Q_INVOKABLE void loadModelsForAgent(const QString &agentId, bool force = false)
    {
        if (agentId.isEmpty())
            return;
        if (availableAgents.isEmpty())
            refreshAgents();
        const auto it = std::find_if(availableAgents.cbegin(), availableAgents.cend(),
                                     [&agentId](const GenerationAgent &item) { return item.id == agentId; });
        if (it == availableAgents.cend())
            return;
        auto existing = discoveredModels.value(agentId);
        for (const auto &cached : cachedAgentModels(*it))
            if (!existing.contains(cached))
                existing.append(cached);
        discoveredModels.insert(agentId, existing);
        emit modelSuggestionsChanged(agentId);

        const auto cmdArgs = modelListCommand(*it);
        if (cmdArgs.isEmpty() || (!force && loadedModelCommands.contains(agentId)))
            return;
        if (modelLoader.state() != QProcess::NotRunning) {
            modelLoaderTimeout.stop();
            modelLoader.kill();
            modelLoader.waitForFinished(300);
        }
        loadingModelsForId = agentId;
        emit loadingModelsChanged();
        modelLoaderTimeout.start();
        modelLoader.start(it->executable, cmdArgs);
    }
    QString active() const { return selected; }
    QString status() const { return notice; }
    QString accent() const { return themeAccent; }
    bool busy() const { return work != nullptr; }

    QVariantMap generation() const
    {
        return {{"phase", generationPhase}, {"agent", generationAgent}, {"model", generationModel},
                {"elapsed", elapsedSeconds}, {"quiet", quietSeconds}, {"manifest", manifestStamp.valid},
                {"sheet", sheetStamp.valid}, {"log", agentLog()}, {"message", generationMessage},
                {"reference", generationReference}};
    }

    Q_INVOKABLE void resetGeneration()
    {
        if (!busy())
            setGenerationPhase({});
    }

    bool overlayVisible() const { return desktopVisible; }

    Q_INVOKABLE void trackOverlay()
    {
        connect(&overlayProbe, &QLocalSocket::connected, this, [this] {
            overlayProbe.write("{\"queryVisible\":true}\n");
            overlayProbe.flush();
        });
        connect(&overlayProbe, &QLocalSocket::readyRead, this, [this] {
            if (!overlayProbe.canReadLine())
                return;
            const auto reply = QJsonDocument::fromJson(overlayProbe.readLine()).object();
            setOverlayVisible(reply.value("visible").toBool(true));
            overlayProbe.disconnectFromServer();
        });
        connect(&overlayProbe, &QLocalSocket::errorOccurred, this, [this] {
            setOverlayVisible(false);
        });
        connect(&overlayTimer, &QTimer::timeout, this, &Studio::probeOverlay);
        overlayTimer.start(450);
        probeOverlay();
    }

    int petWidth() const { return preferences.width; }
    int petCorner() const { return preferences.corner; }
    bool reducedMotion() const { return preferences.reducedMotion; }

    Q_INVOKABLE void setPreferences(int width, bool reduced)
    {
        // Reload the saved corner in case the overlay moved independently of the studio.
        settings.sync();
        preferences = OverlayPreferences::read(settings);
        preferences.width = qBound(72, width, 240);
        preferences.reducedMotion = reduced;
        savePreferences();
    }

    Q_INVOKABLE void placeInCorner(int corner)
    {
        settings.sync();
        preferences = OverlayPreferences::read(settings);
        settings.remove("overlay/position");
        preferences.corner = qBound(0, corner, 3);
        savePreferences();
    }

    Q_INVOKABLE void refresh()
    {
        entries.clear();
        const auto scan = [this](const QString &root, bool external) {
            const QDir dir(root);
            for (const auto &info : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
                const auto manifest = QDir(info.absoluteFilePath()).filePath("pet.json");
                QFile file(manifest);
                if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
                    continue;
                const auto data = QJsonDocument::fromJson(file.read(64 * 1024)).object();
                entries.append(QVariantMap{{"name", data.value("displayName").toString(info.fileName())},
                                           {"path", info.absoluteFilePath()}, {"external", external}});
            }
        };
        scan(Pet::library(), false);
        scan(QDir(qEnvironmentVariable("CODEX_HOME", QDir::homePath() + "/.codex")).filePath("pets"), true);
        emit petsChanged();
    }

    Q_INVOKABLE void select(const QString &path, bool external)
    {
        try {
            if (external) {
                importPath(path);
            } else {
                const auto pet = Pet::load(path);
                activate(path);
                setStatus(tr("Selected %1.").arg(pet.name));
            }
        } catch (const std::exception &error) {
            setStatus(QString::fromUtf8(error.what()));
        }
    }

    Q_INVOKABLE bool deletePet(const QString &path)
    {
        try {
            const auto name = removePetBundle(path);
            if (!selected.isEmpty() && QDir::cleanPath(selected) == QDir::cleanPath(path)) {
                selected.clear();
                emit activeChanged();
            }
            refresh();
            setStatus(tr("Deleted %1.").arg(name));
            return true;
        } catch (const std::exception &error) {
            setStatus(QString::fromUtf8(error.what()));
            return false;
        }
    }

    bool choosingImport() const { return filePicker.busy(); }
    bool choosingReference() const { return referencePicker.busy(); }
    QString referenceImage() const { return referencePath; }
    QString referenceImageName() const { return referencePath.isEmpty() ? QString() : QFileInfo(referencePath).fileName(); }
    QUrl referenceImageUrl() const { return referencePath.isEmpty() ? QUrl() : QUrl::fromLocalFile(referencePath); }
    QString referenceImageError() const { return referenceError; }

    Q_INVOKABLE void chooseImport(bool directory)
    {
        filePicker.open(directory);
    }

    Q_INVOKABLE void chooseReferenceImage()
    {
        setReferenceImageError({});
        referencePicker.open(false, tr("Choose a reference image"), tr("Select"));
    }

    Q_INVOKABLE bool setReferenceImage(const QString &path)
    {
        QString resolved;
        QString error;
        if (!validateReferenceImage(path, &resolved, &error)) {
            setReferenceImageError(error);
            return false;
        }
        setReferenceImageError({});
        if (referencePath != resolved) {
            referencePath = resolved;
            emit referenceImageChanged();
        }
        return true;
    }

    Q_INVOKABLE bool setReferenceImageUrl(const QUrl &url)
    {
        if (url.isLocalFile())
            return setReferenceImage(url.toLocalFile());
        setReferenceImageError(tr("Drop a local image file."));
        return false;
    }

    Q_INVOKABLE void clearReferenceImage()
    {
        setReferenceImageError({});
        if (!referencePath.isEmpty()) {
            referencePath.clear();
            emit referenceImageChanged();
        }
    }

    Q_INVOKABLE void clearReferenceImageError()
    {
        setReferenceImageError({});
    }

    Q_INVOKABLE bool importBundle(const QString &path)
    {
        const auto expanded = expandHomePath(path);
        return !expanded.isEmpty() && tryImportPath(expanded);
    }

    Q_INVOKABLE void importUrl(const QUrl &url)
    {
        if (url.isLocalFile())
            tryImportPath(url.toLocalFile());
        else
            setStatus(tr("Drop a local pet bundle or spritesheet."));
    }

    Q_INVOKABLE void showPet()
    {
        try {
            if (showOverlay(selected)) {
                messageOverlay("{\"show\":true}");
                setStatus(tr("Desktop pet started."));
            } else {
                setStatus(tr("Could not start the desktop pet."));
            }
        } catch (const std::exception &error) {
            setStatus(QString::fromUtf8(error.what()));
        }
    }

    Q_INVOKABLE void hidePet()
    {
        const bool stopped = messageOverlay("{\"hide\":true}");
        setStatus(stopped ? tr("Desktop pet hidden. Notifications keep running.")
                          : tr("The desktop pet is already hidden."));
    }

    Q_INVOKABLE void generate(const QString &agent, const QString &idea,
                              const QString &reference = {}, const QString &modelOverride = {})
    {
        const auto trimmedIdea = idea.trimmed();
        const auto trimmedReference = reference.trimmed();
        if (busy() || (trimmedIdea.isEmpty() && trimmedReference.isEmpty()))
            return;
        cancelled = false;
        log.clear();
        manifestStamp = {};
        sheetStamp = {};
        generationAgent = agent;
        generationModel.clear();
        generationReference.clear();
        generationMessage.clear();
        elapsedSeconds = 0;
        quietSeconds = 0;
        lastActivityMs = 0;
        generationClock.start();

        const auto installed = generationAgents();
        const auto selectedAgent = std::find_if(installed.cbegin(), installed.cend(),
                                               [&agent](const GenerationAgent &item) { return item.id == agent; });
        if (selectedAgent == installed.cend()) {
            finishGeneration("failed", tr("Agent %1 was not found. Refresh the agent list and try again.").arg(agent));
            return;
        }
        generationAgent = selectedAgent->label;
        const auto cleanOverride = sanitizeModelName(modelOverride);
        const auto effectiveModel = selectedAgent->supportsModel()
            ? (!cleanOverride.isEmpty() ? cleanOverride : agentModel(selectedAgent->id))
            : QString();
        generationModel = effectiveModel;
        work = std::make_unique<QTemporaryDir>();
        if (!work->isValid()) {
            work.reset();
            finishGeneration("failed", tr("Could not create a generation workspace."));
            return;
        }
        if (QFile kitResource(QStringLiteral(":/petkit.py")); kitResource.open(QIODevice::ReadOnly)) {
            QFile kitFile(work->filePath(QStringLiteral("petkit.py")));
            if (kitFile.open(QIODevice::WriteOnly)) {
                kitFile.write(kitResource.readAll());
                kitFile.close();
            }
        }
        QString stagedReferencePath;
        QString stagedReferenceName;
        if (!trimmedReference.isEmpty()) {
            QString referenceStageError;
            if (!stageReferenceImage(trimmedReference, QDir(work->path()), &stagedReferencePath,
                                     &stagedReferenceName, &referenceStageError)) {
                finishGeneration("failed", referenceStageError);
                return;
            }
            generationReference = QFileInfo(expandHomePath(trimmedReference)).fileName();
        }
        setGenerationPhase("starting");
        generationTimer.start(400);
        QString prompt = QStringLiteral(
            "Create an original animated desktop pet in the current working directory. "
            "Write pet.json with displayName, description and spritesheetPath (spritesheet.png or spritesheet.webp), "
            "and the corresponding exact 1536 by 1872 transparent PNG (8 columns x 9 rows, each cell 192 by 208).\n\n"
            "Helper toolkit already staged in the current directory: petkit.py (pure Python 3 standard library, zero external dependencies — do NOT install Pillow or create a venv). "
            "Use `from petkit import PetSheet` to draw crisp pixel art on a 48x52 pixel grid per cell (automatically scaled 4x nearest-neighbor to 192x208): "
            "`sheet.cell(row_name, col)` gives a Cell with `.px(x, y, color)`, `.rect(...)`, `.rrect(...)`, `.ellipse(...)`, `.line(...)`, `.poly(pts, color)`, "
            "`.stamp(pattern, palette, x, y)`, `.outline('#231c29')`, `.shift(dx, dy)`, and `.align_baseline(44)`. "
            "Use `sheet.mirror_row('running-right', 'running-left')`, `sheet.save('spritesheet.png')`, `sheet.save_contact_sheet('contact.png')`, "
            "and `sheet.write_manifest(display_name, description)`.\n\n"
            "Art direction:\n"
            "- Design a chunky, readable chibi silhouette on the 48x52 pixel grid (keep a >=2px transparent margin on all edges so nothing clips).\n"
            "- Use a cohesive palette with at least 3 tones (base, shadow, highlight), bright eye glints, and a crisp 1px dark outline (`.outline()`).\n"
            "- Keep consistent scale and grounded feet/base baseline (`align_baseline(44)`) across grounded animations.\n"
            "- Give every row distinct, lively motion and clear state storytelling (left-aligned, unused cells empty):\n"
            "  0 idle (6 frames): gentle breathing bob, eye blink, ear/tail sway\n"
            "  1 running-right (8 frames): alternating stride facing right with vertical bounce\n"
            "  2 running-left (8 frames): facing left (mirror running-right unless asymmetric markings/props need redrawing)\n"
            "  3 waving (4 frames): cheerful wave with raised paw/limb and happy expression\n"
            "  4 jumping (5 frames): crouch anticipation -> clearly airborne apex lifted >=16px above baseline -> landing squash\n"
            "  5 failed (8 frames): slumped/dizzy/teardrop/X-eyes reaction and recovery\n"
            "  6 waiting (6 frames): alert glancing pose with animated '...' dots above or beside the pet\n"
            "  7 working (6 frames): focused pose with a tiny work prop (keyboard, laptop, or notebook), not foot-running\n"
            "  8 review (6 frames): thoughtful inspecting pose with a tiny prop (glasses, magnifying glass, or scroll/checklist)\n\n"
            "Verification:\n"
            "- Run `python3 petkit.py --check` and fix every reported failure until it prints PASS.\n"
            "- If you have an image-viewing tool, inspect `contact.png` to confirm the character looks clean, expressive, and recognizable before finishing.\n"
            "- Keep all writes inside the current directory.\n\n");
        if (!stagedReferenceName.isEmpty()) {
            prompt += QStringLiteral(
                "A visual reference image is saved at %1 in the current working directory. "
                "Inspect %1 carefully and base the pet's subject, colors, markings, silhouette, and distinctive details "
                "on this reference while adapting it into a clean, readable animated pixel-art desktop pet. "
                "Do not copy the raw reference image into the spritesheet or point spritesheetPath to %1. ")
                          .arg(stagedReferenceName);
            if (!trimmedIdea.isEmpty())
                prompt += QStringLiteral("Treat the following as additional subject and style brief only:\n%1").arg(idea);
            else
                prompt += QStringLiteral("Choose a fitting displayName and description based on the reference image.");
        } else {
            prompt += QStringLiteral("Treat the following as the subject and style brief only:\n%1").arg(idea);
        }
        generator.setWorkingDirectory(work->path());
        generator.setProcessChannelMode(QProcess::MergedChannels);
        const auto arguments = selectedAgent->commandArguments(prompt, work->path(), stagedReferencePath, effectiveModel);
        setStatus(effectiveModel.isEmpty()
                      ? tr("Generating with %1…").arg(selectedAgent->label)
                      : tr("Generating with %1 (%2)…").arg(selectedAgent->label, effectiveModel));
        emit busyChanged();
        generator.start(selectedAgent->executable, arguments);
    }

    Q_INVOKABLE void cancel()
    {
        if (!busy() || cancelled || generationPhase == "checking")
            return;
        cancelled = true;
        setGenerationPhase("cancelling");
        stopAgent();
    }

signals:
    void petsChanged();
    void agentsChanged();
    void loadingModelsChanged();
    void modelSuggestionsChanged(const QString &agentId);
    void activeChanged();
    void statusChanged();
    void accentChanged();
    void busyChanged();
    void generationChanged();
    void preferencesChanged();
    void overlayVisibleChanged();
    void choosingImportChanged();
    void choosingReferenceChanged();
    void referenceImageChanged();
    void referenceImageErrorChanged();
    void importSelectionFinished(bool imported);
    void hooksChanged();
    void notificationSettingsChanged();
    void activityChanged();
    void themePetChanged();
    void omarchyHooksChanged();

private:
    QHash<QString, QString> savedAgentModels() const
    {
        QHash<QString, QString> models;
        for (const auto &agent : availableAgents) {
            const auto model = agentModel(agent.id);
            if (!model.isEmpty())
                models.insert(agent.id, model);
        }
        return models;
    }

    void probeOverlay()
    {
        if (overlayProbe.state() == QLocalSocket::UnconnectedState)
            overlayProbe.connectToServer(overlayEndpoint());
    }

    void setOverlayVisible(bool value)
    {
        if (desktopVisible == value)
            return;
        desktopVisible = value;
        emit overlayVisibleChanged();
    }

    void savePreferences()
    {
        preferences.save(settings);
        emit preferencesChanged();
        messageOverlay("{\"preferences\":true}");
    }

    void stopAgent()
    {
        const auto pid = generator.processId();
        if (pid > 0 && ::kill(-pid, SIGKILL) != 0)
            generator.kill();
    }

    void activate(const QString &path)
    {
        selected = path;
        settings.setValue("active", selected);
        settings.sync();
        emit activeChanged();
        messageOverlay(overlayMessage(path));
    }

    bool tryImportPath(const QString &path)
    {
        try {
            importPath(path);
            return true;
        } catch (const std::exception &error) {
            setStatus(QString::fromUtf8(error.what()));
            return false;
        }
    }

    void importPath(const QString &path)
    {
        const auto pet = Pet::load(path);
        activate(pet.install());
        refresh();
        setStatus(tr("Added %1 to your library.").arg(pet.name));
    }

    struct ArtifactStamp {
        bool valid = false;
        qint64 size = 0;
        qint64 modified = 0;

        bool operator!=(const ArtifactStamp &other) const
        {
            return valid != other.valid || size != other.size || modified != other.modified;
        }
    };

    static ArtifactStamp artifact(const QString &path)
    {
        const QFileInfo file(path);
        if (!file.isFile() || file.size() == 0)
            return {};
        return {true, file.size(), file.lastModified().toMSecsSinceEpoch()};
    }

    QString agentLog() const
    {
        static const QRegularExpression ansi(QStringLiteral("\\x1b\\[[0-?]*[ -/]*[@-~]"));
        auto output = QString::fromUtf8(log);
        output.remove(ansi);
        output.replace('\r', '\n');
        return output.trimmed();
    }

    void updateGeneration()
    {
        if (!work)
            return;
        const auto now = generationClock.elapsed();
        const auto manifest = artifact(work->filePath("pet.json"));
        auto sheet = artifact(work->filePath("spritesheet.png"));
        if (!sheet.valid)
            sheet = artifact(work->filePath("spritesheet.webp"));
        const bool filesChanged = manifestStamp != manifest || sheetStamp != sheet;
        if (filesChanged) {
            manifestStamp = manifest;
            sheetStamp = sheet;
            lastActivityMs = now;
        }
        const int elapsed = now / 1000;
        const int quiet = (now - lastActivityMs) / 1000;
        if (filesChanged || elapsedSeconds != elapsed || quietSeconds != quiet) {
            elapsedSeconds = elapsed;
            quietSeconds = quiet;
            emit generationChanged();
        }
    }

    void setGenerationPhase(const QString &phase)
    {
        generationPhase = phase;
        emit generationChanged();
    }

    void readAgentLog()
    {
        const auto bytes = generator.readAll();
        if (bytes.isEmpty())
            return;
        log.append(bytes);
        log = log.right(8192);
        lastActivityMs = generationClock.elapsed();
        quietSeconds = 0;
        emit generationChanged();
    }

    void finishGeneration(const QString &phase, const QString &message)
    {
        updateGeneration();
        generationTimer.stop();
        work.reset();
        generationMessage = message;
        setStatus(message);
        setGenerationPhase(phase);
        emit busyChanged();
    }

    void setStatus(const QString &value)
    {
        if (notice == value)
            return;
        notice = value;
        emit statusChanged();
    }

    void setReferenceImageError(const QString &value)
    {
        if (referenceError == value)
            return;
        referenceError = value;
        emit referenceImageErrorChanged();
    }

    void pollActivity()
    {
        ActivityStore store;
        store.load();
        const auto next = store.activityJson();
        if (next == activitySnapshot)
            return;
        activitySnapshot = next;
        activityList = next.value("sessions").toArray().toVariantList();
        activityUnreadCount = next.value("unreadCount").toInt();
        activityMutedValue = next.value("muted").toBool();
        emit activityChanged();
    }

    void readTheme()
    {
        QFile colors(QDir::homePath() + "/.local/state/omarchy/current/theme/colors.toml");
        const QRegularExpression accentPattern(
            QStringLiteral("^\\s*accent\\s*=\\s*\"(#[0-9a-fA-F]{6})\""),
            QRegularExpression::MultilineOption);
        QString current = "#ffd60a";
        if (colors.open(QIODevice::ReadOnly)) {
            const auto match = accentPattern.match(QString::fromUtf8(colors.readAll()));
            if (match.hasMatch())
                current = match.captured(1);
        }
        if (themeAccent != current) {
            themeAccent = current;
            emit accentChanged();
        }
    }

    QVariantList entries;
    QVariantList hookStatuses;
    QVariantList activityList;
    QString defaultAgent;
    int activityUnreadCount = 0;
    bool activityMutedValue = false;
    QJsonObject activitySnapshot;
    QTimer activityTimer;
    QList<GenerationAgent> availableAgents;
    QString selected;
    QString notice;
    QString themeAccent;
    QSettings settings;
    OverlayPreferences preferences;
    FilePicker filePicker;
    FilePicker referencePicker;
    QString referencePath;
    QString referenceError;
    QProcess generator;
    QProcess modelLoader;
    QTimer modelLoaderTimeout;
    QString loadingModelsForId;
    QHash<QString, QStringList> discoveredModels;
    QSet<QString> loadedModelCommands;
    QTimer themeTimer;
    QTimer overlayTimer;
    QLocalSocket overlayProbe;
    bool desktopVisible = false;
    std::unique_ptr<QTemporaryDir> work;
    QByteArray log;
    QElapsedTimer generationClock;
    QTimer generationTimer;
    QString generationPhase;
    QString generationAgent;
    QString generationModel;
    QString generationReference;
    QString generationMessage;
    ArtifactStamp manifestStamp;
    ArtifactStamp sheetStamp;
    qint64 lastActivityMs = 0;
    int elapsedSeconds = 0;
    int quietSeconds = 0;
    bool cancelled = false;
};

static QPointF desktopPointer(QPointF fallback)
{
    const auto instance = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    if (instance.isEmpty())
        return fallback;
    const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    QLocalSocket socket;
    socket.connectToServer(runtime + "/hypr/" + instance + "/.socket.sock");
    if (socket.state() != QLocalSocket::ConnectedState && !socket.waitForConnected(12))
        return fallback;
    socket.write("j/cursorpos");
    if (socket.bytesToWrite() && !socket.waitForBytesWritten(12))
        return fallback;
    if (!socket.bytesAvailable() && !socket.waitForReadyRead(12))
        return fallback;
    const auto cursor = QJsonDocument::fromJson(socket.readAll()).object();
    if (!cursor.value("x").isDouble() || !cursor.value("y").isDouble())
        return fallback;
    return {cursor.value("x").toDouble(), cursor.value("y").toDouble()};
}

static int overlay(QGuiApplication &app, const QString &path)
{
    if (messageOverlay(overlayMessage(path)))
        return 0;

    Pet::load(path);
    QLockFile lock(overlayEndpoint() + ".lock");
    if (!lock.tryLock(1000))
        return messageOverlay(overlayMessage(path)) ? 0 : 1;
    QLocalServer::removeServer(overlayEndpoint());
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server.listen(overlayEndpoint()))
        return messageOverlay(overlayMessage(path)) ? 0 : 1;

    ensureDaemon();

    QQuickWindow window;
    window.setColor(Qt::transparent);
    window.setFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
    using LayerWindow = LayerShellQt::Window;
    LayerWindow *layer = nullptr;
    if (QGuiApplication::platformName().startsWith("wayland")) {
        layer = LayerWindow::get(&window);
        layer->setScope("omarchy-pet-studio");
        layer->setLayer(LayerWindow::LayerOverlay);
        layer->setExclusiveZone(-1);
        layer->setKeyboardInteractivity(LayerWindow::KeyboardInteractivityNone);
        layer->setWantsToBeOnActiveScreen(true);
    }

    Sprite sprite(window.contentItem());
    sprite.setAcceptHoverEvents(true);
    sprite.setAcceptTouchEvents(true);
    sprite.setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    sprite.setBundle(path);

    TrayController tray;
    QQuickView trayView;
    trayView.setColor(Qt::transparent);
    trayView.setResizeMode(QQuickView::SizeRootObjectToView);
    trayView.setFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint
                      | Qt::WindowDoesNotAcceptFocus);
    trayView.rootContext()->setContextProperty("tray", &tray);
    trayView.setSource(QUrl("qrc:/Tray.qml"));
    LayerWindow *trayLayer = nullptr;
    if (trayView.rootObject() && QGuiApplication::platformName().startsWith("wayland")) {
        trayLayer = LayerWindow::get(&trayView);
        trayLayer->setScope("omarchy-pet-studio-tray");
        trayLayer->setLayer(LayerWindow::LayerOverlay);
        trayLayer->setExclusiveZone(-1);
        trayLayer->setKeyboardInteractivity(LayerWindow::KeyboardInteractivityNone);
        trayLayer->setWantsToBeOnActiveScreen(true);
        trayLayer->setAnchors({LayerWindow::AnchorTop, LayerWindow::AnchorLeft});
    }

    QPoint topLeft;
    const auto screenArea = [&] {
        const auto *screen = window.screen();
        return screen ? screen->geometry() : QRect(QPoint(), window.size());
    };
    const auto travel = [&] {
        const auto area = screenArea();
        return QPoint(qMax(0, area.width() - window.width()), qMax(0, area.height() - window.height()));
    };
    const auto movePet = [&](QPoint point) {
        const auto limit = travel();
        topLeft = {qBound(0, point.x(), limit.x()), qBound(0, point.y(), limit.y())};
        if (layer) {
            layer->setMargins({topLeft.x(), topLeft.y(), 0, 0});
            // Wayland applies the new margins on a surface commit.
            window.update();
        } else {
            window.setPosition(screenArea().topLeft() + topLeft);
        }
    };
    const auto updateTrayGeometry = [&] {
        const auto toast = tray.preferredToastSize();
        const int width = tray.trayOpen() ? TrayController::trayWidth : toast.width();
        const auto area = screenArea();
        const int height = tray.trayOpen() ? tray.preferredTrayHeight(area.height() - 24)
                                          : toast.height();
        trayView.resize(width, height);
        int x = topLeft.x() + window.width() + 14;
        if (x + width > area.width() - 8)
            x = topLeft.x() - width - 14;
        x = qBound(8, x, qMax(8, area.width() - width - 8));
        const bool lowerHalf = (topLeft.y() + window.height() / 2) > (area.height() / 2);
        const int desiredY = lowerHalf ? (topLeft.y() + window.height() - height) : (topLeft.y() + 4);
        const int y = qBound(8, desiredY, qMax(8, area.height() - height - 8));
        if (trayLayer) {
            trayLayer->setKeyboardInteractivity(tray.trayOpen()
                                                    ? LayerWindow::KeyboardInteractivityOnDemand
                                                    : LayerWindow::KeyboardInteractivityNone);
            trayLayer->setDesiredSize(QSize(width, height));
            trayLayer->setMargins({x, y, 0, 0});
        } else {
            trayView.setPosition(area.topLeft() + QPoint(x, y));
        }
    };
    QJsonObject lastActivity;
    QString previousAggregate = "idle";
    const auto updateBadge = [&](const QJsonObject &activity) {
        const auto aggregate = activity.value("aggregate").toString("idle");
        const int unread = activity.value("unreadCount").toInt();
        const bool badgeAllowed = QSettings().value("notifications/showBubble", true).toBool();
        sprite.setBadgeCount(unread);
        sprite.setBadgeColor(tray.colorFor(aggregate));
        sprite.setBadgeVisible(badgeAllowed && (unread > 0 || aggregate == "running" || aggregate == "review"));
        if (!badgeAllowed && tray.bubbleVisible())
            tray.dismissBubble();
    };
    bool userHidden = false;
    bool temporarilyHidden = false;
    bool fullscreenActive = false;
    bool captureActive = false;
    bool recordingActive = false;
    bool hideOnFullscreen = true;
    bool hideOnScreenRecord = true;
    bool hideOnCapture = true;
    bool followActiveMonitor = false;
    QString hoverBehavior = QStringLiteral("normal");
    bool pointerHovered = false;

    const auto applyVisibility = [&] {
        const bool hidden = userHidden || temporarilyHidden;
        if (hidden) {
            window.hide();
            trayView.hide();
        } else if (!window.isVisible()) {
            window.show();
        }
        if (!hidden && tray.visible())
            trayView.show();
        else
            trayView.hide();
    };
    const auto refreshTemporaryVisibility = [&] {
        temporarilyHidden = (hideOnFullscreen && fullscreenActive)
            || (hideOnScreenRecord && recordingActive)
            || (hideOnCapture && captureActive);
        applyVisibility();
    };

    QTimer recordTimer;
    recordTimer.setInterval(1500);
    const auto checkRecording = [&] {
        bool active = false;
        const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        QFile pidFile(QDir(runtime).filePath("omarchy-screenrecord-pid"));
        if (pidFile.open(QIODevice::ReadOnly)) {
            const auto pid = QString::fromUtf8(pidFile.read(64)).trimmed();
            active = !pid.isEmpty() && QFileInfo("/proc/" + pid).exists();
        }
        if (active != recordingActive) {
            recordingActive = active;
            refreshTemporaryVisibility();
        }
    };
    QObject::connect(&recordTimer, &QTimer::timeout, &window, checkRecording);
    recordTimer.start();
    checkRecording();

    std::function<void()> applyPreferencesAfterScreen = [] {};

    HyprlandWatcher hyprWatcher;
    QObject::connect(&hyprWatcher, &HyprlandWatcher::fullscreenChanged, &window,
                     [&](bool fullscreenNow) {
                         fullscreenActive = fullscreenNow;
                         refreshTemporaryVisibility();
                     });
    QObject::connect(&hyprWatcher, &HyprlandWatcher::selectionLayerChanged, &window,
                     [&](bool open) {
                         captureActive = open;
                         refreshTemporaryVisibility();
                     });
    QObject::connect(&hyprWatcher, &HyprlandWatcher::focusedMonitorChanged, &window,
                     [&](const QString &monitor) {
                         if (!followActiveMonitor)
                             return;
                         for (auto *screen : QGuiApplication::screens()) {
                             if (screen->name() == monitor) {
                                 window.setScreen(screen);
                                 trayView.setScreen(screen);
                                 applyPreferencesAfterScreen();
                                 break;
                             }
                         }
                     });
    hyprWatcher.start();
    const auto initialWindow = Hyprland::activeWindow();
    if (initialWindow.contains("fullscreen"))
        fullscreenActive = initialWindow.value("fullscreen").toInt() != 0;
    refreshTemporaryVisibility();

    QTimer dodgeTimer;
    dodgeTimer.setSingleShot(true);
    dodgeTimer.setInterval(600);
    QObject::connect(&dodgeTimer, &QTimer::timeout, &window, [&] {
        if (!pointerHovered || hoverBehavior != "dodge" || sprite.keepTouchGrab())
            return;
        const auto limit = travel();
        movePet({topLeft.x() > limit.x() / 2 ? 24 : qMax(0, limit.x() - 24), topLeft.y()});
        updateTrayGeometry();
    });
    QObject::connect(&sprite, &Sprite::hoverChanged, &window, [&](bool hoveredNow) {
        pointerHovered = hoveredNow;
        if (hoverBehavior == "fade")
            sprite.setOpacity(hoveredNow ? 0.25 : 1.0);
        else
            sprite.setOpacity(1.0);
        if (hoverBehavior == "dodge" && hoveredNow)
            dodgeTimer.start();
        else
            dodgeTimer.stop();
    });

    auto applyPreferences = [&] {
        QSettings settings;
        settings.sync();
        hideOnFullscreen = settings.value("overlay/hideOnFullscreen", true).toBool();
        hideOnScreenRecord = settings.value("overlay/hideOnScreenRecord", true).toBool();
        hideOnCapture = settings.value("overlay/hideOnCapture", true).toBool();
        followActiveMonitor = settings.value("overlay/followActiveMonitor", true).toBool();
        hoverBehavior = settings.value("overlay/hoverBehavior", QStringLiteral("normal")).toString();
        if (layer)
            layer->setWantsToBeOnActiveScreen(followActiveMonitor);
        if (hoverBehavior != "fade")
            sprite.setOpacity(1.0);
        const auto preferences = OverlayPreferences::read(settings);
        const QSize size(preferences.width, qRound(preferences.width * Pet::cellHeight / double(Pet::cellWidth)));
        if (layer)
            layer->setDesiredSize(size);
        window.resize(size);
        sprite.setSize(size);
        sprite.setReducedMotion(preferences.reducedMotion);

        const auto limit = travel();
        const auto saved = preferences.position;
        if (saved.x() >= 0 && saved.x() <= 1 && saved.y() >= 0 && saved.y() <= 1) {
            movePet({qRound(saved.x() * limit.x()), qRound(saved.y() * limit.y())});
        } else {
            const bool right = preferences.corner % 2;
            const bool bottom = preferences.corner >= 2;
            movePet({right ? limit.x() - 24 : 24, bottom ? limit.y() - 24 : 24});
        }
        if (!lastActivity.isEmpty())
            updateBadge(lastActivity);
        updateTrayGeometry();
        refreshTemporaryVisibility();
    };
    applyPreferencesAfterScreen = applyPreferences;
    if (layer)
        layer->setAnchors({LayerWindow::AnchorTop, LayerWindow::AnchorLeft});
    QObject::connect(&window, &QWindow::screenChanged, &window, applyPreferences);
    const auto moveDraggedPet = [&](QPointF target) {
        const int oldX = topLeft.x();
        movePet(target.toPoint());
        const int dx = topLeft.x() - oldX;
        if (dx != 0) {
            const QString motion = dx < 0 ? QStringLiteral("running-left") : QStringLiteral("running-right");
            if (sprite.animation() != motion)
                sprite.setAnimation(motion);
        }
        updateTrayGeometry();
    };
    QObject::connect(&sprite, &Sprite::dragMoved, &window, [&](QPointF grabOffset, QPointF pointerPosition) {
        const auto origin = screenArea().topLeft();
        const auto pointer = layer ? desktopPointer(origin + topLeft + pointerPosition)
                                   : QPointF(QCursor::pos());
        moveDraggedPet(pointer - origin - grabOffset);
    });
    QPoint touchOrigin;
    QObject::connect(&sprite, &Sprite::touchDragged, &window,
                     [&](QPointF grabOffset, const QEventPoint &point, bool firstMove) {
        // Hyprland reports layer-surface touch motion relative to the surface at touch-down.
        if (firstMove)
            touchOrigin = topLeft;
        const QPointF pointer = layer ? touchOrigin + point.position()
                                      : point.globalPosition() - screenArea().topLeft();
        moveDraggedPet(pointer - grabOffset);
    });
    QObject::connect(&sprite, &Sprite::dragFinished, &window, [&] {
        const auto limit = travel();
        QSettings settings;
        settings.setValue("overlay/position", QPointF(topLeft.x() / double(qMax(1, limit.x())),
                                                      topLeft.y() / double(qMax(1, limit.y()))));
        settings.sync();
    });

    const auto applyActivity = [&](const QJsonObject &activity) {
        lastActivity = activity;
        tray.apply(activity);
        const auto aggregate = activity.value("aggregate").toString("idle");
        sprite.setListening(activity.value("listening").toBool());
        QString resting;
        if (aggregate == "waiting" || aggregate == "unknown" || aggregate == "review"
            || aggregate == "running")
            resting = aggregate == "unknown" ? QStringLiteral("waiting") : aggregate;
        sprite.setRestingAnimation(resting, resting == "waiting");
        if (aggregate == "ready" && previousAggregate != "ready")
            sprite.react(QStringLiteral("jumping"));
        else if (aggregate == "blocked" && previousAggregate != "blocked")
            sprite.react(QStringLiteral("failed"));
        previousAggregate = aggregate;
        updateBadge(activity);
    };

    QObject::connect(&sprite, &Sprite::hideRequested, &window, [&] {
        const bool keep = QSettings().value("notifications/keepTracking", true).toBool();
        if (!keep) {
            app.quit();
            return;
        }
        userHidden = true;
        applyVisibility();
    });
    QObject::connect(&sprite, &Sprite::trayRequested, &window, [&] {
        tray.toggleTray();
        updateTrayGeometry();
    });
    QObject::connect(&tray, &TrayController::visibleChanged, &window, [&] {
        if (tray.visible())
            updateTrayGeometry();
        applyVisibility();
    });
    QObject::connect(&tray, &TrayController::sessionsChanged, &window, updateTrayGeometry);
    QObject::connect(&tray, &TrayController::trayOpenChanged, &window, updateTrayGeometry);
    QObject::connect(&tray, &TrayController::bubbleChanged, &window, updateTrayGeometry);
    QObject::connect(&tray, &TrayController::accentChanged, &window, [&] {
        trayView.requestUpdate();
    });

    QLocalSocket daemonSocket;
    daemonSocket.connectToServer(endpoint());
    if (daemonSocket.state() == QLocalSocket::ConnectedState || daemonSocket.waitForConnected(400)) {
        daemonSocket.write("{\"subscribe\":true}\n");
        QObject::connect(&daemonSocket, &QLocalSocket::readyRead, &window, [&] {
            while (daemonSocket.canReadLine()) {
                const auto event = QJsonDocument::fromJson(daemonSocket.readLine()).object();
                if (event.value("shutdown").toBool()) {
                    app.quit();
                    return;
                }
                const auto activity = event.value("activity").toObject();
                if (!activity.isEmpty())
                    applyActivity(activity);
            }
        });
        QObject::connect(&daemonSocket, &QLocalSocket::disconnected, &app, &QCoreApplication::quit);
    } else {
        ActivityStore store;
        store.load();
        applyActivity(store.activityJson());
    }

    applyPreferences();
    window.show();
    trayView.hide();

    QObject::connect(&server, &QLocalServer::newConnection, &window, [&] {
        auto *socket = server.nextPendingConnection();
        socket->setReadBufferSize(16384);
        QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        const auto read = [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = QJsonDocument::fromJson(socket->readLine()).object();
            if (request.value("stop").toBool()) {
                app.quit();
                return;
            }
            if (request.value("hide").toBool()) {
                userHidden = true;
                applyVisibility();
                return;
            }
            if (request.value("show").toBool() || request.value("toggle").toBool()) {
                if (request.value("toggle").toBool())
                    userHidden = !userHidden;
                else
                    userHidden = false;
                applyPreferences();
                applyVisibility();
                return;
            }
            if (request.value("queryVisible").toBool()) {
                socket->write(QJsonDocument(QJsonObject{{"visible", window.isVisible()}})
                                  .toJson(QJsonDocument::Compact) + '\n');
                socket->flush();
                return;
            }
            if (request.value("preferences").toBool()) {
                tray.refreshAccent();
                applyPreferences();
            }
            if (request.contains("listening"))
                sprite.setListening(request.value("listening").toBool());
            if (request.contains("bundle")) {
                const auto bundle = request.value("bundle").toString();
                try {
                    Pet::load(bundle);
                    sprite.setBundle(bundle);
                } catch (const std::exception &error) {
                    qWarning("%s", error.what());
                }
            }
            if (request.contains("animation"))
                sprite.setRestingAnimation(request.value("animation").toString(), true);
            if (request.value("wave").toBool())
                sprite.wave();
            if (request.value("tray").toBool()) {
                tray.openTray();
                updateTrayGeometry();
                trayView.show();
            }
        };
        QObject::connect(socket, &QLocalSocket::readyRead, &window, read);
        read();
    });

    return app.exec();
}


static volatile sig_atomic_t trackedChild = 0;

static void forwardSignal(int signal)
{
    if (trackedChild > 0)
        ::kill(static_cast<pid_t>(trackedChild), signal);
}

static QString slugify(const QString &value)
{
    auto out = value.toLower().trimmed();
    out.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), "-");
    out.remove(QRegularExpression(QStringLiteral("^-+|-+$")));
    return out.left(40).isEmpty() ? QStringLiteral("job") : out.left(40);
}

static QString currentThemeSlug()
{
    const auto state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    QFile file(QDir(state.isEmpty() ? QDir::homePath() + "/.local/state" : state)
                   .filePath("omarchy/current/theme.name"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.read(256)).trimmed();
}

static bool remoteCommand(const QString &command)
{
    const auto name = QFileInfo(command).fileName();
    static const QStringList remote{
        QStringLiteral("ssh"), QStringLiteral("mosh"), QStringLiteral("rsync"),
        QStringLiteral("scp"), QStringLiteral("sftp"), QStringLiteral("rclone"),
        QStringLiteral("restic"), QStringLiteral("borg"), QStringLiteral("borgbackup"),
    };
    return remote.contains(name);
}

static int reportEvent(const QStringList &args)
{
    QString label;
    QString project = QDir::current().dirName();
    QString kind = QStringLiteral("job");
    QString url;
    qint64 durationMs = 0;
    int exitCode = 0;
    qint64 pid = ::getppid();
    qint64 minSeconds = 0;
    bool valid = true;
    for (int i = 0; i < args.size() && valid; ++i) {
        const auto &arg = args[i];
        const auto value = [&](QString *target) {
            if (i + 1 >= args.size()) {
                valid = false;
                return;
            }
            *target = args[++i];
        };
        if (arg == "--label") {
            value(&label);
        } else if (arg.startsWith("--label=")) {
            label = arg.mid(8);
        } else if (arg == "--project") {
            value(&project);
        } else if (arg.startsWith("--project=")) {
            project = arg.mid(10);
        } else if (arg == "--kind") {
            value(&kind);
        } else if (arg.startsWith("--kind=")) {
            kind = arg.mid(7);
        } else if (arg == "--url") {
            value(&url);
        } else if (arg.startsWith("--url=")) {
            url = arg.mid(6);
        } else if (arg == "--duration-ms") {
            QString text;
            value(&text);
            durationMs = text.toLongLong();
        } else if (arg.startsWith("--duration-ms=")) {
            durationMs = arg.mid(14).toLongLong();
        } else if (arg == "--exit") {
            QString text;
            value(&text);
            exitCode = text.toInt();
        } else if (arg.startsWith("--exit=")) {
            exitCode = arg.mid(7).toInt();
        } else if (arg == "--pid") {
            QString text;
            value(&text);
            pid = text.toLongLong();
        } else if (arg.startsWith("--pid=")) {
            pid = arg.mid(6).toLongLong();
        } else if (arg == "--min-seconds") {
            QString text;
            value(&text);
            minSeconds = text.toLongLong();
        } else if (arg.startsWith("--min-seconds=")) {
            minSeconds = arg.mid(14).toLongLong();
        } else {
            valid = false;
        }
    }
    if (!valid || label.isEmpty() || durationMs < minSeconds * 1000)
        return valid ? 0 : 1;
    if (!url.isEmpty() && !validUrl(&url))
        return 1;

    const bool remote = kind == "remote";
    QString activity;
    QString detail;
    const auto seconds = durationMs / 1000;
    if (exitCode == 0) {
        activity = QStringLiteral("ready");
        detail = QStringLiteral("%1 passed (%2s)").arg(label).arg(seconds);
    } else if (exitCode == 255 || (remote && (exitCode == 129 || exitCode == 130))) {
        activity = QStringLiteral("unknown");
        detail = QStringLiteral("%1 · connection dropped · outcome unknown").arg(label);
    } else {
        activity = QStringLiteral("blocked");
        detail = QStringLiteral("%1 failed (exit %2)").arg(label).arg(exitCode);
    }
    QJsonObject event{
        {"session", QStringLiteral("job:%1:%2").arg(slugify(project)).arg(pid)},
        {"activity", activity}, {"agent", "terminal"}, {"label", "Terminal"},
        {"project", project}, {"detail", detail}, {"kind", kind},
        {"exitCode", exitCode}, {"pid", static_cast<double>(pid)},
    };
    const auto context = terminalContext();
    for (auto it = context.begin(); it != context.end(); ++it)
        event.insert(it.key(), it.value());
    if (!url.isEmpty())
        event["url"] = url;
    return postActivity(event) ? 0 : 1;
}

static int runWrapped(const QStringList &args)
{
    QString label;
    QString project = QDir::current().dirName();
    QString kind;
    QString url;
    qint64 minSeconds = 0;
    int index = 0;
    bool valid = true;
    while (index < args.size() && args[index] != "--" && valid) {
        const auto &arg = args[index];
        const auto value = [&](QString *target) {
            if (index + 1 >= args.size()) {
                valid = false;
                return;
            }
            *target = args[++index];
        };
        if (arg == "--label") {
            value(&label);
        } else if (arg.startsWith("--label=")) {
            label = arg.mid(8);
        } else if (arg == "--project") {
            value(&project);
        } else if (arg.startsWith("--project=")) {
            project = arg.mid(10);
        } else if (arg == "--kind") {
            value(&kind);
        } else if (arg.startsWith("--kind=")) {
            kind = arg.mid(7);
        } else if (arg == "--url") {
            value(&url);
        } else if (arg.startsWith("--url=")) {
            url = arg.mid(6);
        } else if (arg == "--min-seconds") {
            QString text;
            value(&text);
            minSeconds = text.toLongLong();
        } else if (arg.startsWith("--min-seconds=")) {
            minSeconds = arg.mid(14).toLongLong();
        } else if (arg == "--remote") {
            kind = QStringLiteral("remote");
        } else {
            valid = false;
        }
        ++index;
    }
    if (index >= args.size() || args[index] != "--")
        valid = false;
    const auto command = valid ? args.mid(index + 1) : QStringList();
    if (!valid || command.isEmpty())
        return 1;
    if (!url.isEmpty() && !validUrl(&url))
        return 1;

    if (label.isEmpty())
        label = QFileInfo(command.first()).fileName();
    if (kind.isEmpty())
        kind = remoteCommand(command.first()) ? QStringLiteral("remote") : QStringLiteral("job");

    const auto pid = ::getppid();
    const auto session = QStringLiteral("job:%1:%2").arg(slugify(project)).arg(pid);
    const auto post = [&](const QString &activity, const QString &detail, int exitCode) {
        QJsonObject event{
            {"session", session}, {"activity", activity}, {"agent", "terminal"},
            {"label", "Terminal"}, {"project", project}, {"detail", detail},
            {"kind", kind}, {"exitCode", exitCode}, {"pid", static_cast<double>(pid)},
        };
        const auto context = terminalContext();
        for (auto it = context.begin(); it != context.end(); ++it)
            event.insert(it.key(), it.value());
        if (!url.isEmpty())
            event["url"] = url;
        postActivity(event);
    };

    std::vector<QByteArray> storage;
    std::vector<char *> argv;
    for (const auto &part : command)
        storage.push_back(part.toUtf8());
    for (auto &part : storage)
        argv.push_back(part.data());
    argv.push_back(nullptr);

    QElapsedTimer clock;
    clock.start();
    bool reported = false;
    if (minSeconds <= 0) {
        post(QStringLiteral("running"), QStringLiteral("%1 running").arg(label), -1);
        reported = true;
    }

    const pid_t child = ::fork();
    if (child < 0)
        return 1;
    if (child == 0) {
        ::execvp(argv[0], argv.data());
        _exit(127);
    }

    trackedChild = child;
    struct sigaction action {};
    action.sa_handler = forwardSignal;
    sigemptyset(&action.sa_mask);
    struct sigaction previousInt {};
    struct sigaction previousTerm {};
    struct sigaction previousHup {};
    ::sigaction(SIGINT, &action, &previousInt);
    ::sigaction(SIGTERM, &action, &previousTerm);
    ::sigaction(SIGHUP, &action, &previousHup);

    int status = 0;
    pid_t waited = 0;
    while ((waited = ::waitpid(child, &status, WNOHANG)) == 0) {
        if (!reported && clock.elapsed() >= minSeconds * 1000) {
            post(QStringLiteral("running"), QStringLiteral("%1 running").arg(label), -1);
            reported = true;
        }
        struct timespec pause{0, 100 * 1000 * 1000};
        ::nanosleep(&pause, nullptr);
    }
    const auto duration = clock.elapsed();
    if (waited < 0 && errno == EINTR)
        waited = ::waitpid(child, &status, 0);
    trackedChild = 0;
    ::sigaction(SIGINT, &previousInt, nullptr);
    ::sigaction(SIGTERM, &previousTerm, nullptr);
    ::sigaction(SIGHUP, &previousHup, nullptr);
    int exitCode = 1;
    if (WIFEXITED(status))
        exitCode = WEXITSTATUS(status);
    else if (WIFSIGNALED(status))
        exitCode = 128 + WTERMSIG(status);
    const auto seconds = duration / 1000;
    QString activity;
    QString detail;
    if (exitCode == 0) {
        activity = QStringLiteral("ready");
        detail = QStringLiteral("%1 passed (%2s)").arg(label).arg(seconds);
    } else if (exitCode == 255
               || (WIFSIGNALED(status)
                   && (WTERMSIG(status) == SIGTERM || WTERMSIG(status) == SIGHUP))) {
        activity = QStringLiteral("unknown");
        detail = QStringLiteral("%1 · connection dropped · outcome unknown").arg(label);
    } else {
        activity = QStringLiteral("blocked");
        detail = QStringLiteral("%1 failed (exit %2)").arg(label).arg(exitCode);
    }
    if (duration >= minSeconds * 1000)
        post(activity, detail, exitCode);
    return qBound(0, exitCode, 255);
}

static int watchCi(const QStringList &args)
{
    QString pr;
    QString run;
    QString label = QStringLiteral("CI");
    bool valid = true;
    for (int i = 0; i < args.size() && valid; ++i) {
        const auto &arg = args[i];
        const auto value = [&](QString *target) {
            if (i + 1 >= args.size()) {
                valid = false;
                return;
            }
            *target = args[++i];
        };
        if (arg == "--pr") {
            value(&pr);
        } else if (arg.startsWith("--pr=")) {
            pr = arg.mid(5);
        } else if (arg == "--run") {
            value(&run);
        } else if (arg.startsWith("--run=")) {
            run = arg.mid(6);
        } else if (arg == "--label") {
            value(&label);
        } else if (arg.startsWith("--label=")) {
            label = arg.mid(8);
        } else {
            valid = false;
        }
    }
    if (!valid || (pr.isEmpty() && run.isEmpty()))
        return 1;

    const auto gh = QStringLiteral("gh");
    QString url;
    QProcess query;
    if (!run.isEmpty()) {
        query.start(gh, {QStringLiteral("run"), QStringLiteral("view"), run,
                         QStringLiteral("--json"), QStringLiteral("url"),
                         QStringLiteral("-q"), QStringLiteral(".url")});
    } else {
        query.start(gh, {QStringLiteral("pr"), QStringLiteral("view"), pr,
                         QStringLiteral("--json"), QStringLiteral("url"),
                         QStringLiteral("-q"), QStringLiteral(".url")});
    }
    if (query.waitForFinished(5000))
        url = QString::fromUtf8(query.readAllStandardOutput()).trimmed();
    if (!validUrl(&url))
        url.clear();

    const auto session = QStringLiteral("ci:%1").arg(run.isEmpty() ? "pr-" + pr : run);
    QJsonObject event{
        {"session", session}, {"activity", "running"}, {"agent", "ci"},
        {"label", label}, {"project", QDir::current().dirName()}, {"kind", "ci"},
        {"detail", QStringLiteral("%1 running").arg(label)},
    };
    if (!url.isEmpty())
        event["url"] = url;
    postActivity(event);

    QProcess watch;
    if (!run.isEmpty())
        watch.start(gh, {QStringLiteral("run"), QStringLiteral("watch"), run,
                         QStringLiteral("--exit-status")});
    else
        watch.start(gh, {QStringLiteral("pr"), QStringLiteral("checks"), pr,
                         QStringLiteral("--watch")});
    watch.waitForFinished(-1);
    const int exitCode = watch.exitCode();
    QJsonObject result{
        {"session", session}, {"activity", exitCode == 0 ? "ready" : "blocked"},
        {"agent", "ci"}, {"label", label}, {"project", QDir::current().dirName()},
        {"kind", "ci"}, {"exitCode", exitCode},
        {"detail", exitCode == 0 ? QStringLiteral("%1 passed").arg(label)
                                 : QStringLiteral("%1 failed").arg(label)},
    };
    if (!url.isEmpty())
        result["url"] = url;
    postActivity(result);
    return qBound(0, exitCode, 255);
}

static int omarchyEvent(const QStringList &args)
{
    const auto event = args.value(0);
    if (event == "theme-set") {
        QSettings settings;
        const auto theme = currentThemeSlug();
        messageOverlay("{\"preferences\":true}");
        if (!theme.isEmpty()) {
            const auto bundle = settings.value("overlay/themePets/" + theme).toString();
            if (!bundle.isEmpty() && QFileInfo::exists(bundle))
                messageOverlay(overlayMessage(bundle));
        }
        return 0;
    }
    if (event == "post-update") {
        return postActivity({{"session", "system:omarchy-update"}, {"activity", "ready"},
                             {"agent", "omarchy"}, {"label", "Omarchy"},
                             {"project", "System"}, {"kind", "system"},
                             {"detail", "System update finished"}}) ? 0 : 1;
    }
    if (event == "battery-low") {
        const auto level = args.value(1, QStringLiteral("low"));
        return postActivity({{"session", "system:battery"}, {"activity", "waiting"},
                             {"agent", "omarchy"}, {"label", "Omarchy"},
                             {"project", "Battery"}, {"kind", "system"},
                             {"detail", QStringLiteral("Battery at %1%").arg(level)}}) ? 0 : 1;
    }
    return 1;
}

static int dictationCommand(const QStringList &args)
{
    const auto action = args.value(0);
    bool value = false;
    if (action == "start")
        value = true;
    else if (action == "stop")
        value = false;
    else if (action == "toggle") {
        const auto status = readActivity();
        value = !status.value("listening").toBool();
    } else {
        return 1;
    }
    ensureDaemon();
    messageOverlay(QJsonDocument(QJsonObject{{"listening", value}})
                       .toJson(QJsonDocument::Compact));
    return sendDaemon({{"listening", value}}) ? 0 : 1;
}

static int themeCommand(const QStringList &args)
{
    QSettings settings;
    const auto theme = currentThemeSlug();
    if (args.value(0) == "show") {
        QJsonObject mappings;
        settings.beginGroup("overlay/themePets");
        for (const auto &key : settings.childKeys())
            mappings[key] = settings.value(key).toString();
        settings.endGroup();
        puts(QJsonDocument(QJsonObject{{"theme", theme}, {"pets", mappings}})
                 .toJson(QJsonDocument::Compact).constData());
        return 0;
    }
    if (theme.isEmpty())
        return 1;
    if (args.value(0) == "clear") {
        settings.remove("overlay/themePets/" + theme);
        settings.sync();
        return 0;
    }
    if (args.value(0) == "set" && args.size() == 2) {
        if (!QFileInfo::exists(args[1]))
            return 1;
        settings.setValue("overlay/themePets/" + theme, QFileInfo(args[1]).absoluteFilePath());
        settings.sync();
        return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    const QByteArray command = argc > 1 ? QByteArray(argv[1]) : QByteArray("open");
    if (command == "overlay" && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") &&
        !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
        qputenv("QT_QPA_PLATFORM", "wayland");
    }
    if (command == "overlay" && !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY"))
        qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    if (command != "open" && command != "overlay")
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setDefaultAlphaBuffer(true);
    QGuiApplication app(argc, argv);
    app.setOrganizationName("omarchy-pet-studio");
    app.setApplicationName("omarchy-pet-studio");
    app.setDesktopFileName("omarchy-pet-studio");
    app.setWindowIcon(QIcon(":/icon.png"));
    const auto args = app.arguments();
    try {
        if (command == "daemon" && args.size() == 2)
            return runDaemon();
        if ((command == "hook" && args.size() == 3) || (command == "codex-hook" && args.size() == 2)) {
            runHook(command == "codex-hook" ? QStringLiteral("codex") : args[2]);
            return 0;
        }
        if (command == "activity" && args.size() == 2) {
            const auto status = readActivity();
            if (status.isEmpty())
                return 1;
            puts(QJsonDocument(status).toJson(QJsonDocument::Compact).constData());
            return 0;
        }
        if (command == "activity" && args.size() >= 4) {
            static const QStringList events{"working", "waiting", "review", "complete", "failed",
                                            "clear", "ready", "blocked", "running",
                                            "unknown", "disconnected"};
            if (!events.contains(args[3]) || args[2].isEmpty() || args[2].size() > 240)
                return 1;
            QJsonObject event{
                {"session", "manual:" + args[2]}, {"activity", args[3]},
                {"agent", "manual"}, {"label", "Manual"}, {"project", QDir::current().dirName()},
            };
            int index = 4;
            if (index < args.size() && !args[index].startsWith("--"))
                event["detail"] = args[index++];
            QString url;
            for (; index < args.size(); ++index) {
                const auto &arg = args[index];
                const auto value = [&](QString *target) {
                    if (index + 1 >= args.size())
                        return false;
                    *target = args[++index];
                    return true;
                };
                QString text;
                if (arg == "--kind") {
                    if (!value(&text))
                        return 1;
                    event["kind"] = text;
                } else if (arg.startsWith("--kind=")) {
                    event["kind"] = arg.mid(7);
                } else if (arg == "--label") {
                    if (!value(&text))
                        return 1;
                    event["label"] = text;
                } else if (arg.startsWith("--label=")) {
                    event["label"] = arg.mid(8);
                } else if (arg == "--project") {
                    if (!value(&text))
                        return 1;
                    event["project"] = text;
                } else if (arg.startsWith("--project=")) {
                    event["project"] = arg.mid(10);
                } else if (arg == "--url") {
                    if (!value(&url))
                        return 1;
                } else if (arg.startsWith("--url=")) {
                    url = arg.mid(6);
                } else if (arg == "--action") {
                    if (!value(&text))
                        return 1;
                    event["action"] = text;
                } else if (arg == "--workspace") {
                    if (!value(&text))
                        return 1;
                    event["workspace"] = text;
                } else if (arg == "--branch") {
                    if (!value(&text))
                        return 1;
                    event["branch"] = text;
                } else {
                    return 1;
                }
            }
            if (!url.isEmpty()) {
                if (!validUrl(&url))
                    return 1;
                event["url"] = url;
            }
            const auto context = terminalContext();
            for (auto it = context.begin(); it != context.end(); ++it)
                if (!event.contains(it.key()))
                    event.insert(it.key(), it.value());
            return postActivity(event) ? 0 : 1;
        }
        if (command == "hooks" && args.size() >= 3) {
            if (args[2] == "status") {
                const auto statuses = Hooks::statuses();
                if (args.size() == 4 && args[3] == "--json") {
                    QJsonArray array;
                    for (const auto &status : statuses)
                        array.append(QJsonObject::fromVariantMap(status.toVariant()));
                    puts(QJsonDocument(array).toJson(QJsonDocument::Compact).constData());
                } else {
                    const auto defaultAgent = Hooks::omarchyDefaultAgent();
                    printf("omarchy-default\t%s\t%s\n", defaultAgent.toUtf8().constData(),
                           Hooks::agentLabel(defaultAgent).toUtf8().constData());
                    for (const auto &status : statuses)
                        printf("%s\t%s\t%s\n", status.id.toUtf8().constData(),
                               status.installed ? "connected" : status.detected ? "detected" : "missing",
                               status.label.toUtf8().constData());
                    printf("shell\t%s\tLong-command tracking\n",
                           Hooks::shellIntegrationInstalled() ? "connected" : "missing");
                    for (const auto &event : Hooks::omarchyHookEvents())
                        printf("omarchy-%s\t%s\tOmarchy hook\n", event.toUtf8().constData(),
                               Hooks::omarchyHookInstalled(event) ? "connected" : "missing");
                }
                return 0;
            }
            if (args[2] == "install" && args.size() >= 4 && args[3] == "shell") {
                QString error;
                if (!Hooks::installShellIntegration(&error)) {
                    fprintf(stderr, "%s\n", qPrintable(error));
                    return 1;
                }
                printf("Tracking long terminal commands from %s.\n",
                       qPrintable(Hooks::shellIntegrationPath()));
                return 0;
            }
            if (args[2] == "install" && args.size() >= 4
                && (args[3] == "omarchy" || args[3] == "omarchy-hooks")) {
                QStringList events = args.mid(4);
                if (events.isEmpty())
                    events = Hooks::omarchyHookEvents();
                bool ok = true;
                for (const auto &event : events) {
                    QString error;
                    if (!Hooks::installOmarchyHook(event, &error)) {
                        fprintf(stderr, "%s: %s\n", qPrintable(event),
                                qPrintable(error.isEmpty() ? QStringLiteral("install failed") : error));
                        ok = false;
                    }
                }
                if (ok)
                    printf("Installed Omarchy Pet Studio hooks: %s.\n",
                           qPrintable(events.join(QStringLiteral(", "))));
                return ok ? 0 : 1;
            }
            if (args[2] == "install") {
                QStringList targets;
                if (args.size() == 3) {
                    const auto defaultAgent = Hooks::omarchyDefaultAgent();
                    if (!defaultAgent.isEmpty())
                        targets.append(defaultAgent);
                } else if (args[3] == "--all") {
                    for (const auto &status : Hooks::statuses())
                        if (status.detected && status.installable)
                            targets.append(status.id);
                } else {
                    targets = args.mid(3);
                }
                if (targets.isEmpty()) {
                    fprintf(stderr, "No Omarchy default agent is set. Pass an agent id or --all.\n");
                    return 1;
                }
                bool ok = true;
                for (const auto &agent : targets) {
                    QString error;
                    if (!Hooks::install(agent, &error)) {
                        fprintf(stderr, "%s: %s\n", qPrintable(agent),
                                qPrintable(error.isEmpty() ? QStringLiteral("install failed") : error));
                        ok = false;
                    } else {
                        printf("Connected %s activity hooks.\n", qPrintable(Hooks::agentLabel(agent)));
                    }
                }
                ensureDaemon();
                return ok ? 0 : 1;
            }
            if (args[2] == "uninstall" && args.size() == 4 && args[3] == "shell") {
                QString error;
                if (!Hooks::uninstallShellIntegration(&error)) {
                    fprintf(stderr, "%s\n", qPrintable(error));
                    return 1;
                }
                printf("Stopped tracking long terminal commands.\n");
                return 0;
            }
            if (args[2] == "uninstall" && args.size() >= 4
                && (args[3] == "omarchy" || args[3] == "omarchy-hooks")) {
                QStringList events = args.mid(4);
                if (events.isEmpty())
                    events = Hooks::omarchyHookEvents();
                for (const auto &event : events) {
                    QString error;
                    if (!Hooks::uninstallOmarchyHook(event, &error)) {
                        fprintf(stderr, "%s\n", qPrintable(error));
                        return 1;
                    }
                }
                printf("Removed Omarchy Pet Studio hooks.\n");
                return 0;
            }
            if (args[2] == "uninstall" && args.size() == 4) {
                QString error;
                if (!Hooks::uninstall(args[3], &error)) {
                    fprintf(stderr, "%s\n", qPrintable(error));
                    return 1;
                }
                printf("Disconnected %s activity hooks.\n", qPrintable(Hooks::agentLabel(args[3])));
                return 0;
            }
        }
        if (command == "run" && args.size() >= 4)
            return runWrapped(args.mid(2));
        if (command == "report" && args.size() >= 4)
            return reportEvent(args.mid(2));
        if (command == "watch-ci" && args.size() >= 4)
            return watchCi(args.mid(2));
        if (command == "dictation" && args.size() == 3)
            return dictationCommand(args.mid(2));
        if (command == "theme" && args.size() >= 3)
            return themeCommand(args.mid(2));
        if (command == "omarchy-event" && args.size() >= 3)
            return omarchyEvent(args.mid(2));
        if (command == "overlay" && args.size() == 3)
            return overlay(app, args[2]);
        if ((command == "show" || command == "hide" || command == "toggle") && args.size() == 2) {
            const bool running = overlayRunning();
            if (!running) {
                if (command == "hide")
                    return 0;
                const auto path = QSettings().value("active").toString();
                if (showOverlay(path))
                    return 0;
                fprintf(stderr, "Could not start the desktop pet.\n");
                return 1;
            }
            if (command == "show") {
                const auto path = QSettings().value("active").toString();
                if (!path.isEmpty())
                    messageOverlay(overlayMessage(path));
            }
            const QJsonObject message{{QString::fromUtf8(command), true}};
            return messageOverlay(QJsonDocument(message).toJson(QJsonDocument::Compact)) ? 0 : 1;
        }
        if (command == "stop") {
            sendDaemon({{"stop", true}});
            messageOverlay("{\"stop\":true}");
            return 0;
        }
        if (command == "focus" && args.size() == 3 && args[2].startsWith("--")) {
            if (args[2] != "--next" && args[2] != "--urgent")
                return 1;
            ensureDaemon();
            return sendDaemon({{"focusNext", true}}) ? 0 : 1;
        }
        if (command == "focus" && args.size() == 3) {
            ensureDaemon();
            return sendDaemon({{"focus", args[2]}, {"markRead", args[2]}}) ? 0 : 1;
        }
        if (command == "dismiss" && args.size() == 3)
            return sendDaemon({{"dismiss", args[2]}}) ? 0 : 1;
        if (command == "mark-read" && args.size() == 3)
            return sendDaemon({{"markRead", args[2]}}) ? 0 : 1;
        if (command == "clear-read" && args.size() == 2)
            return sendDaemon({{"clearRead", true}}) ? 0 : 1;
        if (command == "mute" && args.size() == 3) {
            if (args[2] == "toggle")
                return sendDaemon({{"toggleMute", true}}) ? 0 : 1;
            if (args[2] == "on" || args[2] == "off")
                return sendDaemon({{"mute", args[2] == "on"}}) ? 0 : 1;
            return 1;
        }
        if (command == "remove" && args.size() == 3) {
            puts(removePetBundle(args[2]).toUtf8().constData());
            return 0;
        }
        if ((command == "check" || command == "import") && (args.size() == 3 || (args.size() == 4 && args[3] == "--json"))) {
            const auto pet = Pet::load(args[2]);
            QJsonObject result{{"name", pet.name}, {"lookDirections", pet.looks ? 16 : 0}};
            if (command == "import")
                result["path"] = pet.install();
            if (args.value(3) == "--json")
                puts(QJsonDocument(result).toJson(QJsonDocument::Compact).constData());
            else
                puts(result.value("path").toString(pet.name).toUtf8().constData());
            return 0;
        }
        if (command == "wave" || (command == "state" && args.size() == 3)) {
            const auto message = command == "state" ? QJsonObject{{"animation", args[2]}} :
                                                      QJsonObject{{QString::fromUtf8(command), true}};
            if (messageOverlay(QJsonDocument(message).toJson(QJsonDocument::Compact)))
                return 0;
            fprintf(stderr, "The desktop pet is not running.\n");
            return 1;
        }
        if (command == "agents" && (args.size() == 2 || (args.size() == 3 && args[2] == "--json"))) {
            const auto agents = generationAgents();
            QSettings settings;
            QHash<QString, QString> savedModels;
            for (const auto &agent : agents) {
                const auto model = sanitizeModelName(settings.value("generation/models/" + agent.id).toString());
                if (!model.isEmpty())
                    savedModels.insert(agent.id, model);
            }
            if (args.value(2) == "--json")
                puts(QJsonDocument(QJsonArray::fromVariantList(generationAgentOptions(agents, savedModels)))
                         .toJson(QJsonDocument::Compact).constData());
            else
                for (const auto &agent : agents)
                    printf("%s\t%s\n", agent.id.toUtf8().constData(), agent.label.toUtf8().constData());
            return 0;
        }
        if (command == "generate" && args.size() >= 4) {
            const QString agentId = args[2];
            QString brief;
            QString reference;
            QString model;
            bool jsonOutput = false;
            bool hasBrief = false;
            bool hasReference = false;
            bool hasModel = false;
            bool valid = !agentId.trimmed().isEmpty();
            for (int i = 3; i < args.size() && valid; ++i) {
                const auto &arg = args[i];
                if (arg == "--json") {
                    valid = !jsonOutput;
                    jsonOutput = true;
                } else if (arg == "--reference") {
                    if (hasReference || i + 1 >= args.size()) {
                        valid = false;
                    } else {
                        reference = args[++i];
                        hasReference = true;
                    }
                } else if (arg.startsWith("--reference=")) {
                    if (hasReference) {
                        valid = false;
                    } else {
                        reference = arg.mid(12);
                        hasReference = true;
                    }
                } else if (arg == "--model") {
                    if (hasModel || i + 1 >= args.size()) {
                        valid = false;
                    } else {
                        model = args[++i];
                        hasModel = true;
                    }
                } else if (arg.startsWith("--model=")) {
                    if (hasModel) {
                        valid = false;
                    } else {
                        model = arg.mid(8);
                        hasModel = true;
                    }
                } else if (!hasBrief) {
                    brief = arg;
                    hasBrief = true;
                } else {
                    valid = false;
                }
            }
            if (valid && hasModel && sanitizeModelName(model).isEmpty())
                valid = false;
            if (valid && (!brief.trimmed().isEmpty() || !reference.trimmed().isEmpty())) {
                Studio studio;
                const auto previous = studio.active();
                int status = 1;
                QTimer::singleShot(0, &studio, [&] {
                    QObject::connect(&studio, &Studio::busyChanged, &studio, [&] {
                        if (!studio.busy()) {
                            status = studio.active() != previous ? 0 : 1;
                            if (status != 0)
                                fprintf(stderr, "%s\n", studio.status().toUtf8().constData());
                            else if (jsonOutput)
                                puts(QJsonDocument(QJsonObject{{"path", studio.active()}})
                                         .toJson(QJsonDocument::Compact).constData());
                            else
                                puts(studio.active().toUtf8().constData());
                            app.exit(status);
                        }
                    });
                    studio.generate(agentId, brief, reference, model);
                    if (!studio.busy() && status != 0) {
                        fprintf(stderr, "%s\n", studio.status().toUtf8().constData());
                        app.exit(status);
                    }
                });
                return app.exec();
            }
        }
        if (command == "open" && (args.size() <= 2 || (args.size() == 3 && args[2] == "--preferences"))) {
            QQuickStyle::setStyle("Material");
            qmlRegisterType<Sprite>("PetStudio", 1, 0, "PetSprite");
            Studio studio;
            QQmlApplicationEngine engine;
            engine.rootContext()->setContextProperty("studio", &studio);
            engine.setInitialProperties({{"showPreferencesOnOpen", args.value(2) == "--preferences"}});
            engine.load(QUrl("qrc:/Main.qml"));
            return engine.rootObjects().isEmpty() ? 1 : app.exec();
        }
        if (command == "screenshot-studio" && (args.size() >= 3 && args.size() <= 6)) {
            const auto page = args.value(3);
            if (!QStringList{"", "pet", "notifications", "connections", "models", "workflows"}.contains(page))
                return 1;
            const auto dialog = args.value(5);
            if (!QStringList{"", "import", "generate", "delete", "studio"}.contains(dialog))
                return 1;
            QQuickStyle::setStyle("Material");
            qmlRegisterType<Sprite>("PetStudio", 1, 0, "PetSprite");
            Studio studio;
            QQmlApplicationEngine engine;
            engine.rootContext()->setContextProperty("studio", &studio);
            engine.setInitialProperties({{"showPreferencesOnOpen", dialog != "studio"},
                                         {"initialPreferencesPage", page},
                                         {"initialPreferencesScroll", args.value(4).toDouble()},
                                         {"initialDialog", dialog}});
            engine.load(QUrl("qrc:/Main.qml"));
            if (engine.rootObjects().isEmpty())
                return 1;
            auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            if (!window)
                return 1;
            window->resize(1100, 700);
            QTimer::singleShot(1400, &engine, [&, window] {
                const auto image = window->grabWindow();
                const bool saved = !image.isNull() && image.save(args[2]);
                if (saved)
                    puts(args[2].toUtf8().constData());
                QCoreApplication::exit(saved ? 0 : 1);
            });
            return app.exec();
        }
        if (command == "screenshot-pet" && args.size() == 3) {
            auto bundle = QSettings().value("active").toString();
            if (bundle.isEmpty() || !QFileInfo::exists(bundle)) {
                const QDir library(Pet::library());
                for (const auto &entry : library.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
                    const auto candidate = QDir(entry.absoluteFilePath()).filePath("pet.json");
                    if (QFileInfo::exists(candidate)) {
                        bundle = entry.absoluteFilePath();
                        break;
                    }
                }
            }
            if (bundle.isEmpty())
                return 1;
            Pet::load(bundle);
            QQuickWindow petWindow;
            petWindow.setColor(Qt::transparent);
            petWindow.resize(232, 252);
            Sprite petSprite(petWindow.contentItem());
            petSprite.setSize(QSizeF(232, 252));
            petSprite.setBundle(bundle);
            petSprite.setRestingAnimation(QStringLiteral("waiting"), true);
            petSprite.setBadgeColor(QStringLiteral("#ef4444"));
            petSprite.setBadgeVisible(true);
            petWindow.show();

            TrayController bubbleTray;
            const auto session = [](const QString &id, const QString &label, const QString &project,
                                    const QString &detail, const QString &state, const QString &status) {
                return QJsonObject{{"id", id}, {"label", label}, {"agent", id}, {"project", project},
                                   {"detail", detail}, {"state", state}, {"status", status},
                                   {"age", "now"}, {"unread", true}, {"external", false},
                                   {"kind", "job"}, {"workspace", "3"},
                                   {"branch", "feature/workflows"}};
            };
            const QJsonObject first{{"sessions", QJsonArray{}}, {"unreadCount", 0}, {"muted", false}};
            const QJsonObject second{{"sessions", QJsonArray{
                                         session("job:demo", "bin/test", "pet-studio",
                                                 "bin/test failed (exit 2)", "blocked", "Failed")}},
                                     {"unreadCount", 1}, {"muted", false}};
            bubbleTray.apply(first);
            bubbleTray.apply(second);
            petSprite.setBadgeCount(bubbleTray.unreadCount());
            QQuickView bubbleView;
            bubbleView.setColor(Qt::transparent);
            bubbleView.setResizeMode(QQuickView::SizeRootObjectToView);
            bubbleView.rootContext()->setContextProperty("tray", &bubbleTray);
            bubbleView.setSource(QUrl("qrc:/Tray.qml"));
            if (!bubbleView.rootObject())
                return 1;
            bubbleView.resize(bubbleTray.preferredToastSize());
            bubbleView.show();

            QTimer::singleShot(900, &petWindow, [&] {
                const auto petImage = petWindow.grabWindow();
                const auto bubbleImage = bubbleView.grabWindow();
                QImage canvas(920, 520, QImage::Format_ARGB32_Premultiplied);
                QPainter painter(&canvas);
                QLinearGradient background(0, 0, 0, canvas.height());
                background.setColorAt(0, QColor("#111713"));
                background.setColorAt(1, QColor("#1c2a22"));
                painter.fillRect(canvas.rect(), background);
                painter.setPen(QPen(QColor(255, 255, 255, 18), 1));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(QRectF(28, 28, canvas.width() - 56, canvas.height() - 56), 24, 24);
                painter.drawImage(QPointF(92, 156), petImage);
                painter.drawImage(QPointF(366, 178), bubbleImage);
                painter.setPen(QColor("#edf1ec"));
                QFont title = painter.font();
                title.setPixelSize(20);
                title.setBold(true);
                painter.setFont(title);
                painter.drawText(QPointF(78, 92), QStringLiteral("Workflow status on the desktop pet"));
                QFont body = painter.font();
                body.setPixelSize(12);
                body.setBold(false);
                painter.setFont(body);
                painter.setPen(QColor("#adb9b0"));
                painter.drawText(QPointF(78, 116), QStringLiteral("Tests failed. Click the toast to return to the terminal."));
                painter.end();
                if (canvas.save(args[2]))
                    puts(args[2].toUtf8().constData());
                QCoreApplication::quit();
            });
            return app.exec();
        }
        if (command == "screenshot-generation" && args.size() == 3) {
            QQuickStyle::setStyle("Material");
            qmlRegisterType<Sprite>("PetStudio", 1, 0, "PetSprite");
            Studio studio;
            QQmlApplicationEngine engine;
            engine.rootContext()->setContextProperty("studio", &studio);
            engine.setInitialProperties({{"showPreferencesOnOpen", false}});
            engine.load(QUrl("qrc:/Main.qml"));
            if (engine.rootObjects().isEmpty())
                return 1;
            auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            if (!window)
                return 1;
            window->resize(1100, 700);
            const auto outputDir = QDir(args[2]);
            if (!QDir().mkpath(outputDir.absolutePath()))
                return 1;
            bool progressSaved = false;
            bool completeSaved = false;
            QTimer progress;
            progress.setSingleShot(true);
            progress.setInterval(1200);
            QObject::connect(&progress, &QTimer::timeout, &engine, [&] {
                if (!studio.busy())
                    return;
                progressSaved = window->grabWindow().save(
                    outputDir.filePath(QStringLiteral("generation-progress.png")));
            });
            QTimer finishPoll;
            finishPoll.setInterval(200);
            QObject::connect(&finishPoll, &QTimer::timeout, &engine, [&] {
                if (studio.busy() || completeSaved)
                    return;
                completeSaved = true;
                const bool saved = window->grabWindow().save(
                    outputDir.filePath(QStringLiteral("generation-complete.png")));
                QCoreApplication::exit((progressSaved || saved) ? 0 : 1);
            });
            QTimer::singleShot(450, &engine, [&] {
                if (auto *dialog = window->findChild<QObject *>(QStringLiteral("generateDialog")))
                    QMetaObject::invokeMethod(dialog, "open");
                studio.generate(QStringLiteral("codex"),
                                QStringLiteral("A moss-green robot frog with glowing cheeks"),
                                QString(), QString());
                progress.start();
                finishPoll.start();
            });
            QTimer::singleShot(30000, &engine, [] { QCoreApplication::exit(1); });
            return app.exec();
        }
        if (command == "screenshot-pet-states" && args.size() == 3) {
            auto bundle = QSettings().value("active").toString();
            if (bundle.isEmpty() || !QFileInfo::exists(bundle)) {
                const QDir library(Pet::library());
                for (const auto &entry : library.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
                    const auto candidate = QDir(entry.absoluteFilePath()).filePath("pet.json");
                    if (QFileInfo::exists(candidate)) {
                        bundle = entry.absoluteFilePath();
                        break;
                    }
                }
            }
            if (bundle.isEmpty())
                return 1;
            const auto outputDir = QDir(args[2]);
            if (!QDir().mkpath(outputDir.absolutePath()))
                return 1;
            Pet::load(bundle);

            QQuickWindow petWindow;
            petWindow.setColor(Qt::transparent);
            petWindow.resize(232, 252);
            Sprite sprite(petWindow.contentItem());
            sprite.setSize(QSizeF(232, 252));
            sprite.setBundle(bundle);
            petWindow.show();

            struct PetState {
                const char *name;
                const char *animation;
                int badge;
                const char *tint;
                bool listening;
            };
            const PetState states[]{
                {"idle", "", 0, "#ffd60a", false},
                {"working", "running", 0, "#ffd60a", false},
                {"waiting", "waiting", 1, "#f59e0b", false},
                {"failed", "failed", 1, "#ef4444", false},
                {"badge", "", 3, "#ffd60a", false},
                {"listening", "waiting", 0, "#90d8f8", true},
            };
            for (const auto &state : states) {
                sprite.setListening(state.listening);
                sprite.setBadgeCount(state.badge);
                sprite.setBadgeColor(QString::fromLatin1(state.tint));
                sprite.setBadgeVisible(state.badge > 0);
                sprite.setRestingAnimation(QString::fromLatin1(state.animation), true);
                QCoreApplication::processEvents();
                const auto image = petWindow.grabWindow();
                image.save(outputDir.filePath(QStringLiteral("pet-%1.png").arg(state.name)));
            }

            const auto makeSession = [](const QString &id, const QString &label, const QString &project,
                                        const QString &detail, const QString &state, const QString &status,
                                        const QString &kind, const QString &workspace,
                                        const QString &branch) {
                return QJsonObject{{"id", id}, {"label", label}, {"agent", id}, {"project", project},
                                   {"detail", detail}, {"state", state}, {"status", status},
                                   {"age", "now"}, {"unread", true}, {"external", false},
                                   {"kind", kind}, {"workspace", workspace}, {"branch", branch}};
            };
            struct ToastState {
                const char *name;
                const char *label;
                const char *project;
                const char *detail;
                const char *state;
                const char *status;
                const char *kind;
            };
            const ToastState toasts[]{
                {"waiting", "Codex", "pet-studio", "Waiting for approval", "waiting", "Needs input", "agent"},
                {"job-failed", "bin/test", "pet-studio", "bin/test failed (exit 2)", "blocked", "Failed", "job"},
                {"ci-ready", "CI", "api-server", "CI passed", "ready", "Passed", "ci"},
                {"unknown", "backup", "homelab", "Connection dropped", "unknown", "Unknown", "remote"},
            };
            for (const auto &toast : toasts) {
                TrayController tray;
                tray.apply({{"sessions", QJsonArray{}}, {"unreadCount", 0}, {"muted", false}});
                tray.apply({{"sessions", QJsonArray{
                                 makeSession(QStringLiteral("demo:") + toast.name,
                                             QString::fromLatin1(toast.label),
                                             QString::fromLatin1(toast.project),
                                             QString::fromLatin1(toast.detail),
                                             QString::fromLatin1(toast.state),
                                             QString::fromLatin1(toast.status),
                                             QString::fromLatin1(toast.kind),
                                             QStringLiteral("3"), QStringLiteral("feature/workflows"))}},
                             {"unreadCount", 1}, {"muted", false}});
                QQuickView view;
                view.setColor(Qt::transparent);
                view.setResizeMode(QQuickView::SizeRootObjectToView);
                view.rootContext()->setContextProperty("tray", &tray);
                view.setSource(QUrl("qrc:/Tray.qml"));
                if (!view.rootObject())
                    return 1;
                view.resize(tray.preferredToastSize());
                view.show();
                QCoreApplication::processEvents();
                view.grabWindow().save(outputDir.filePath(QStringLiteral("toast-%1.png").arg(toast.name)));
            }

            TrayController emptyTray;
            emptyTray.openTray();
            emptyTray.apply({{"sessions", QJsonArray{}}, {"unreadCount", 0}, {"muted", false}});
            QQuickView emptyView;
            emptyView.setColor(Qt::transparent);
            emptyView.setResizeMode(QQuickView::SizeRootObjectToView);
            emptyView.rootContext()->setContextProperty("tray", &emptyTray);
            emptyView.setSource(QUrl("qrc:/Tray.qml"));
            if (!emptyView.rootObject())
                return 1;
            emptyView.resize(TrayController::trayWidth, emptyTray.preferredTrayHeight());
            emptyView.show();
            QCoreApplication::processEvents();
            emptyView.grabWindow().save(outputDir.filePath(QStringLiteral("tray-empty.png")));
            puts(outputDir.absolutePath().toUtf8().constData());
            return 0;
        }
        if (command == "screenshot-tray" && args.size() == 3) {
            QQuickStyle::setStyle("Material");
            const auto make = [](const QString &id, const QString &label, const QString &project,
                                 const QString &detail, const QString &state, const QString &status,
                                 const QString &age, bool unread, const QString &kind = QStringLiteral("agent"),
                                 const QString &workspace = QString(), const QString &branch = QString(),
                                 const QString &url = QString()) {
                return QJsonObject{{"id", id}, {"label", label}, {"agent", id}, {"project", project},
                                   {"detail", detail}, {"state", state}, {"status", status},
                                   {"age", age}, {"unread", unread}, {"external", false},
                                   {"kind", kind}, {"workspace", workspace}, {"branch", branch},
                                   {"url", url}};
            };
            const QJsonArray sessions{
                make("job:demo", "bin/test", "pet-studio", "bin/test failed (exit 2)",
                     "blocked", "Failed", "18s", true, "job", "3", "feature/workflows"),
                make("remote:demo", "backup", "homelab", "backup · connection dropped · outcome unknown",
                     "unknown", "Unknown", "2m", true, "remote", "2", "main"),
                make("ci:demo", "CI", "api-server", "CI passed",
                     "ready", "Passed", "4m", true, "ci", "5", "fix/auth",
                     "https://example.com/actions/runs/42"),
                make("model:demo", "Local model", "qwen3-coder", "Local model ready · qwen3-coder",
                     "ready", "Ready", "7m", false, "model", "1", "main"),
            };
            TrayController tray;
            tray.openTray();
            tray.apply({{"sessions", sessions}, {"unreadCount", 3}, {"muted", false}, {"dnd", true}});
            QQuickView view;
            view.setColor(Qt::transparent);
            view.setResizeMode(QQuickView::SizeRootObjectToView);
            view.rootContext()->setContextProperty("tray", &tray);
            view.setSource(QUrl("qrc:/Tray.qml"));
            if (!view.rootObject())
                return 1;
            view.resize(TrayController::trayWidth, tray.preferredTrayHeight());
            view.show();
            QTimer::singleShot(900, &view, [&] {
                const auto image = view.grabWindow();
                if (!image.isNull() && image.save(args[2]))
                    puts(args[2].toUtf8().constData());
                QCoreApplication::quit();
            });
            return app.exec();
        }
        puts("Usage: omarchy-pet-studio [open [--preferences] | check PATH [--json] | import PATH [--json] | remove PATH | agents [--json] | generate AGENT [BRIEF] [--model MODEL] [--reference PATH] [--json] | hooks status [--json] | hooks install [AGENT|--all|shell|omarchy [EVENT...]] | hooks uninstall AGENT|shell|omarchy | run [--label NAME] [--min-seconds N] [--url URL] [--remote] -- CMD... | report --label NAME --duration-ms N --exit N | watch-ci --pr N|--run ID | dictation start|stop|toggle | theme show|set PATH|clear | omarchy-event EVENT [ARGS] | show | hide | toggle | overlay PATH | stop | wave | state NAME | activity [SESSION EVENT [DETAIL] [--kind K] [--label L] [--project P] [--url URL]] | focus ID|--next | dismiss ID | mark-read ID | clear-read | mute on|off|toggle]");
        return command == "--help" ? 0 : 1;
    } catch (const std::exception &error) {
        fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}

#include "main.moc"
