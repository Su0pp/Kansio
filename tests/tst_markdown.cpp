// The Markdown preview of Quick Look: pictures have to fit, also several beside each other.
#include "fshelper.h"
#include "helpers.h"

#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextTable>

class TestMarkdown : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;
    FsHelper m_fs;

    // What is shown for this text in a preview this wide.
    void show(QTextDocument &doc, const QString &markdown, int width)
    {
        doc.setDocumentMargin(0);
        doc.setHtml(m_fs.markdownHtml(markdown, m_dir.filePath("README.md"), "#c0caf5", "#7aa2f7", "#222222", "#888888", width));
        doc.setTextWidth(width);
    }
    static QList<QSizeF> pictures(const QTextDocument &doc)
    {
        QList<QSizeF> out;
        for (QTextBlock b = doc.begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it)
                if (it.fragment().charFormat().isImageFormat()) {
                    const QTextImageFormat f = it.fragment().charFormat().toImageFormat();
                    for (int i = 0; i < it.fragment().length(); ++i)
                        out << QSizeF(f.width(), f.height());
                }
        return out;
    }

private slots:
    void initTestCase()
    {
        const QList<std::pair<const char *, QSize>> files{{"wide.png", {2560, 1440}}, {"tall.png", {900, 1400}}, {"icon.png", {32, 32}}};
        for (const auto &[name, size] : files) {
            QImage i(size, QImage::Format_RGB32);
            i.fill(Qt::blue);
            QVERIFY(i.save(m_dir.filePath(name)));
        }
    }

    void fits_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("count");
        QTest::newRow("alone") << "![a](wide.png)" << 1;
        QTest::newRow("two columns") << "| | |\n|---|---|\n| ![a](wide.png) | ![b](wide.png) |\n| A | B |\n| ![c](tall.png) | |\n| C | |" << 3;
        QTest::newRow("three columns") << "| a | b | c |\n|---|---|---|\n| ![a](wide.png) | ![b](wide.png) | ![c](wide.png) |" << 3;
        QTest::newRow("five columns") << "| a | b | c | d | e |\n|---|---|---|---|---|\n| ![a](wide.png) | ![b](wide.png) | ![c](wide.png) | ![d](wide.png) | ![e](wide.png) |" << 5;
        QTest::newRow("no alt text") << "| a | b |\n|---|---|\n| ![](wide.png) | ![](wide.png) |\n\n`![](wide.png)`" << 2;
        QTest::newRow("centred columns") << "| a | b |\n|:-:|:-:|\n| ![a](wide.png) | ![b](wide.png) |" << 2;
        QTest::newRow("two in a cell") << "| a | b |\n|---|---|\n| ![a](wide.png) ![b](wide.png) | ![c](wide.png) |" << 3;
        QTest::newRow("beside text") << "| a | b |\n|---|---|\n| ![a](wide.png) | Some words about the picture that is on the left of them |" << 1;
        QTest::newRow("html with widths") << "| a | b |\n|---|---|\n| <img src=\"wide.png\" width=\"900\"> | <img src=\"wide.png\" width=\"900\"> |" << 2;
        QTest::newRow("centred row") << "<p align=\"center\">\n<img src=\"wide.png\" width=\"400\">\n<img src=\"wide.png\" width=\"400\">\n<img src=\"wide.png\" width=\"400\">\n</p>" << 3;
    }
    void fits()
    {
        QFETCH(QString, text);
        QFETCH(int, count);
        for (int width : {500, 1000, 2100}) {
            QTextDocument doc;
            show(doc, text, width);
            const auto shown = pictures(doc);
            QCOMPARE(shown.size(), count);
            QVERIFY2(doc.size().width() <= width, qPrintable(QString("%1 in %2").arg(doc.size().width()).arg(width)));
            for (const QSizeF &s : shown)
                QVERIFY2(s.width() >= width / 6.0 || s.width() >= 400, qPrintable(QString("only %1 in %2").arg(s.width()).arg(width)));
        }
    }

    // A small picture keeps its size, and leaves its room to the large one beside it.
    void iconBesideScreenshot()
    {
        QTextDocument doc;
        show(doc, "| a | b |\n|---|---|\n| ![a](icon.png) | ![b](wide.png) |", 1000);
        const auto shown = pictures(doc);
        QCOMPARE(shown.size(), 2);
        QCOMPARE(shown.at(0), QSizeF(32, 32));
        QVERIFY(shown.at(1).width() > 800);
        QVERIFY(doc.size().width() <= 1000);
    }

    // Every picture is laid over its own place, inside the preview and not over another.
    void places()
    {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nTextEdit { width: 1000; textFormat: TextEdit.RichText; wrapMode: TextEdit.Wrap; font.pixelSize: 14 }", {});
        std::unique_ptr<QObject> edit(component.create());
        QVERIFY2(edit, qPrintable(component.errorString()));
        edit->setProperty("text", m_fs.markdownHtml("Words ![i](icon.png) words\n\n| | |\n|---|---|\n| ![a](wide.png) | ![b](tall.png) |\n| A | B |\n| ![c](wide.png) | |\n",
                                                    m_dir.filePath("README.md"), "#c0caf5", "#7aa2f7", "#222222", "#888888", 992));
        const QVariantList list = m_fs.textPictures(edit->property("textDocument").value<QQuickTextDocument *>());
        QCOMPARE(list.size(), 4);
        QList<QRectF> rects;
        for (const QVariant &v : list) {
            const QVariantMap m = v.toMap();
            rects << QRectF(m["x"].toDouble(), m["y"].toDouble(), m["width"].toDouble(), m["height"].toDouble());
        }
        const QRectF all(0, 0, 1000, edit->property("implicitHeight").toDouble());
        for (int i = 0; i < rects.size(); ++i) {
            QVERIFY(all.contains(rects.at(i)));
            for (int j = 0; j < i; ++j)
                QVERIFY(!rects.at(i).intersects(rects.at(j)));
        }
        QCOMPARE(list.at(0).toMap()["source"].toUrl(), QUrl::fromLocalFile(m_dir.filePath("icon.png")));
        QCOMPARE(rects.at(0).size(), QSizeF(32, 32));
        QVERIFY(rects.at(0).x() > 20);
        QVERIFY(rects.at(2).x() > 490 && rects.at(1).x() < 20);
        QVERIFY(rects.at(3).y() > rects.at(2).bottom());
    }

    // The line spacing is for text; on a picture it would be a gap as tall as part of it.
    void noGapBelow()
    {
        QTextDocument doc;
        show(doc, "![a](wide.png)", 1000);
        QVERIFY2(doc.size().height() < 562 + 40, qPrintable(QString::number(doc.size().height())));
    }
};

KANSIO_TEST_MAIN(TestMarkdown)
#include "tst_markdown.moc"
