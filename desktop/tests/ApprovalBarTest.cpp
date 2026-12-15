#include "ApprovalBar.h"

#include <QtTest>

#include <QLabel>
#include <QPushButton>
#include <QTextBrowser>
#include <QToolButton>

namespace {

ApprovalRequest makeRequest()
{
    ApprovalRequest request;
    request.toolName = QStringLiteral("clipboard_read");
    request.intent = QStringLiteral("wants to READ YOUR CLIPBOARD");
    request.reason = QStringLiteral("the clipboard can contain passwords, codes and private text");
    request.target = QStringLiteral("/home/u/.ssh/id_rsa");
    request.preview.kind = QStringLiteral("summary");
    request.preview.title = QStringLiteral("clipboard_read");
    request.preview.text = QStringLiteral("path=/home/u/.ssh/id_rsa");
    request.preview.truncated = false;
    request.persistentAllowed = true;
    request.arguments = QJsonObject{{QStringLiteral("path"), QStringLiteral("/home/u/.ssh/id_rsa")}};
    return request;
}

} // namespace

class ApprovalBarTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void showsRequestDetails();
    void alwaysButtonHiddenWhenNotPersistent();
    void denyEmitsOnce();
    void allowOnceEmits();
    void escapeDismissesOnce();
    void enterAllowsOnce();
    void argumentsToggleShowsJson();
    void previewExpands();
};

void ApprovalBarTest::initTestCase()
{
    qRegisterMetaType<ApprovalKind>("ApprovalKind");
}

void ApprovalBarTest::showsRequestDetails()
{
    ApprovalBar bar;
    const ApprovalRequest request = makeRequest();
    bar.showRequest(request, 1, 2);

    QVERIFY(bar.isShowing());
    QVERIFY(bar.isVisible());

    QCOMPARE(bar.findChild<QLabel *>(QStringLiteral("intentLabel"))->text(), request.intent);
    QCOMPARE(bar.findChild<QLabel *>(QStringLiteral("reasonLabel"))->text(), request.reason);
    QCOMPARE(bar.findChild<QLabel *>(QStringLiteral("toolLabel"))->text(),
             QStringLiteral("clipboard_read"));
    QCOMPARE(bar.findChild<QLabel *>(QStringLiteral("counterLabel"))->text(),
             QStringLiteral("· 1 of 2"));
    QCOMPARE(bar.findChild<QTextBrowser *>(QStringLiteral("argumentsView"))->isVisible(), false);

    QLabel *icon = bar.findChild<QLabel *>(QStringLiteral("warningIcon"));
    QVERIFY(icon != nullptr);
    QVERIFY(icon->pixmap().size().width() > 0);
    QVERIFY(bar.findChild<QTextBrowser *>(QStringLiteral("previewView"))
                ->toPlainText()
                .contains(QStringLiteral("path=")));
}

void ApprovalBarTest::alwaysButtonHiddenWhenNotPersistent()
{
    ApprovalBar bar;
    ApprovalRequest request = makeRequest();
    request.persistentAllowed = false;
    bar.showRequest(request, 1, 1);
    QVERIFY(bar.findChild<QPushButton *>(QStringLiteral("alwaysButton"))->isHidden());

    request.persistentAllowed = true;
    bar.showRequest(request, 1, 1);
    QVERIFY(!bar.findChild<QPushButton *>(QStringLiteral("alwaysButton"))->isHidden());
}

void ApprovalBarTest::denyEmitsOnce()
{
    ApprovalBar bar;
    bar.showRequest(makeRequest(), 1, 1);

    QSignalSpy spy(&bar, &ApprovalBar::decided);
    bar.findChild<QPushButton *>(QStringLiteral("denyButton"))->click();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).value<ApprovalKind>(), ApprovalKind::Deny);
    QVERIFY(!bar.isShowing());

    bar.findChild<QPushButton *>(QStringLiteral("denyButton"))->click();
    QCOMPARE(spy.count(), 1);
}

void ApprovalBarTest::allowOnceEmits()
{
    ApprovalBar bar;
    bar.showRequest(makeRequest(), 1, 1);

    QSignalSpy spy(&bar, &ApprovalBar::decided);
    bar.findChild<QPushButton *>(QStringLiteral("allowOnceButton"))->click();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).value<ApprovalKind>(), ApprovalKind::AllowOnce);
    QVERIFY(!bar.isShowing());
}

void ApprovalBarTest::escapeDismissesOnce()
{
    ApprovalBar bar;
    bar.showRequest(makeRequest(), 1, 1);

    QSignalSpy spy(&bar, &ApprovalBar::dismissed);
    QTest::keyClick(&bar, Qt::Key_Escape);
    QCOMPARE(spy.count(), 1);
    QVERIFY(!bar.isShowing());

    QTest::keyClick(&bar, Qt::Key_Escape);
    QCOMPARE(spy.count(), 1);
}

void ApprovalBarTest::enterAllowsOnce()
{
    ApprovalBar bar;
    bar.showRequest(makeRequest(), 1, 1);

    QSignalSpy spy(&bar, &ApprovalBar::decided);
    QTest::keyClick(&bar, Qt::Key_Return);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).value<ApprovalKind>(), ApprovalKind::AllowOnce);
}

void ApprovalBarTest::argumentsToggleShowsJson()
{
    ApprovalBar bar;
    bar.showRequest(makeRequest(), 1, 1);

    QToolButton *toggle = bar.findChild<QToolButton *>(QStringLiteral("argumentsToggle"));
    QTextBrowser *view = bar.findChild<QTextBrowser *>(QStringLiteral("argumentsView"));

    QCOMPARE(toggle->arrowType(), Qt::RightArrow);
    toggle->click();
    QCOMPARE(toggle->arrowType(), Qt::DownArrow);
    QVERIFY(view->isVisible());
    QVERIFY(toggle->isChecked());

    toggle->click();
    QCOMPARE(toggle->arrowType(), Qt::RightArrow);
    QVERIFY(!view->isVisible());
}

void ApprovalBarTest::previewExpands()
{
    ApprovalBar bar;
    ApprovalRequest request = makeRequest();
    request.preview.truncated = true;
    bar.showRequest(request, 1, 1);
    QApplication::processEvents();

    QToolButton *toggle = bar.findChild<QToolButton *>(QStringLiteral("previewToggle"));
    QVERIFY(toggle->isVisible());

    QTextBrowser *preview = bar.findChild<QTextBrowser *>(QStringLiteral("previewView"));
    const int before = preview->height();
    toggle->click();
    QApplication::processEvents();
    QVERIFY(preview->height() > before);
}

QTEST_MAIN(ApprovalBarTest)

#include "ApprovalBarTest.moc"
