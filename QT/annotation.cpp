#include "annotation.h"
#include <QPainter>
#include <QFile>
#include <QTextStream>
#include <QXmlStreamWriter>
#include <QFileDialog>
#include <QMessageBox>
#include <QApplication>
#include <QDebug>
#include <QImageReader>

const QVector<QColor> AnnotationScene::CLASS_COLORS = {
    Qt::red, Qt::blue, Qt::green, Qt::yellow, Qt::cyan,
    Qt::magenta, Qt::darkRed, Qt::darkBlue, Qt::darkGreen,
    Qt::darkYellow, Qt::darkCyan, Qt::darkMagenta, Qt::gray,
    Qt::darkGray, Qt::lightGray, Qt::white, QColor("#DDDDDD"),
    QColor("#FF6B6B"), QColor("#4ECDC4"), QColor("#45B7D1"), QColor("#96CEB4")
};

AnnotationScene::AnnotationScene(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(400, 300);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);
}

AnnotationScene::~AnnotationScene() = default;

void AnnotationScene::loadImage(const QString &filePath)
{
    if (!QFile::exists(filePath)) {
        qWarning() << "[AnnotationScene] 文件不存在:" << filePath;
        return;
    }

    // 读取文件头，判断真实格式
    QFile probe(filePath);
    if (probe.open(QIODevice::ReadOnly)) {
        QByteArray header = probe.read(8);
        probe.close();
        QByteArray magic;
        if (header.size() >= 3) {
            unsigned char b0 = (unsigned char)header[0];
            unsigned char b1 = (unsigned char)header[1];
            unsigned char b2 = (unsigned char)header[2];
            if (b0 == 0xFF && b1 == 0xD8 && b2 == 0xFF) {
                magic = "JPEG";
            } else if (b0 == 0x89 && b1 == 0x50 && b2 == 0x4E) {
                magic = "PNG";
            } else if (b0 == 0x42 && b1 == 0x4D) {
                magic = "BMP";
            } else if (b0 == 0x52 && b1 == 0x49 && b2 == 0x46) {
                magic = "WEBP/RIFF";
            } else {
                magic = QByteArray("UNKNOWN(") + header.left(4).toHex() + ")";
            }
        }
        qDebug() << "[AnnotationScene] 文件真实格式:" << magic << "  路径:" << filePath;
    }

    QImage img(filePath);
    if (img.isNull()) {
        // 尝试通过 QImageReader 获得更详细的错误信息
        QImageReader reader(filePath);
        qWarning() << "[AnnotationScene] QImage 加载失败:" << filePath
                   << "\n  支持的格式:" << QImageReader::supportedImageFormats()
                   << "\n  Reader错误:" << reader.errorString();

        // fallback：不依赖扩展名，让 Qt 自动探测格式
        reader.setAutoDetectImageFormat(true);
        reader.setFileName(filePath);
        img = reader.read();
        if (img.isNull()) {
            qWarning() << "[AnnotationScene] fallback 仍然失败，错误:" << reader.errorString();
            return;
        }
        qDebug() << "[AnnotationScene] fallback 加载成功，格式:" << reader.format();
    }
    m_image = img;
    m_imgPath = filePath;
    m_imgW = img.width();
    m_imgH = img.height();
    m_boxes.clear();
    m_history.clear();
    // 关键：设置最小尺寸，确保画布有可用空间
    updateScale();
    update();
    emit boxCountChanged(0);
    qDebug() << "[AnnotationScene] 图片加载成功:" << filePath << "尺寸:" << m_imgW << "x" << m_imgH;
}

void AnnotationScene::refresh() { update(); }

void AnnotationScene::syncBoxGeometry(BBoxData &box)
{
    if (m_imgW <= 0 || m_imgH <= 0) return;

    box.pw = qBound(1.0, box.pw, double(m_imgW));
    box.ph = qBound(1.0, box.ph, double(m_imgH));
    box.px = qBound(0.0, box.px, double(m_imgW) - box.pw);
    box.py = qBound(0.0, box.py, double(m_imgH) - box.ph);

    box.x = box.px / m_imgW;
    box.y = box.py / m_imgH;
    box.w = box.pw / m_imgW;
    box.h = box.ph / m_imgH;

    box.xmin = qRound(box.px);
    box.ymin = qRound(box.py);
    box.xmax = qRound(box.px + box.pw);
    box.ymax = qRound(box.py + box.ph);
}

void AnnotationScene::clearBoxes()
{
    pushHistory();
    m_boxes.clear();
    update();
    emit boxCountChanged(0);
}

void AnnotationScene::updateScale()
{
    if (m_image.isNull()) return;
    double scaleX = (double)width() / m_imgW;
    double scaleY = (double)height() / m_imgH;
    m_scale = qMin(scaleX, scaleY);
    m_offset = QPoint((width() - int(m_imgW * m_scale)) / 2,
                      (height() - int(m_imgH * m_scale)) / 2);
}

void AnnotationScene::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateScale();
    update();
}

void AnnotationScene::wheelEvent(QWheelEvent *event)
{
    if (m_image.isNull()) return;
    double delta = event->angleDelta().y() > 0 ? 1.1 : 0.9;
    m_scale = qBound(0.05, m_scale * delta, 20.0);
    update();
}

void AnnotationScene::paintEvent(QPaintEvent *event)
{
    QPainter p(this);
    p.fillRect(rect(), QColor("#1e1e1e"));

    if (m_image.isNull()) {
        p.setPen(QColor("#555"));
        p.drawText(rect(), Qt::AlignCenter, "No image loaded");
        return;
    }

    // 绘制棋盘格背景（透明区域可见）
    QImage bg(20, 20, QImage::Format_ARGB32);
    bg.fill(QColor("#2d2d2d"));
    QPainter bgp(&bg);
    bgp.fillRect(0, 0, 10, 10, QColor("#252525"));
    bgp.fillRect(10, 10, 10, 10, QColor("#252525"));
    bgp.end();
    p.drawTiledPixmap(rect(), QPixmap::fromImage(bg));

    // 绘制缩放后的图像
    p.save();
    p.translate(m_offset);
    p.scale(m_scale, m_scale);
    p.drawImage(0, 0, m_image);
    p.restore();

    // 绘制标注框
    if (m_drawing) {
        QRect r = QRect(m_drawStart, m_drawEnd).normalized();
        QColor c = CLASS_COLORS.at(m_curClassId % CLASS_COLORS.size());
        QPen pen(c, 2, Qt::DashLine);
        p.setPen(pen);
        p.setBrush(QBrush(c.lighter(160)));
        p.setOpacity(0.3);
        p.drawRect(r);
        p.setOpacity(1.0);
    }

    for (const BBoxData &box : m_boxes) {
        // Boxes are stored in image-normalized coordinates.  Convert only at
        // paint time so zooming, fitting and panning never corrupt annotations.
        QRect r(m_offset.x() + qRound(box.x * m_imgW * m_scale),
                m_offset.y() + qRound(box.y * m_imgH * m_scale),
                qRound(box.w * m_imgW * m_scale),
                qRound(box.h * m_imgH * m_scale));
        QColor c = CLASS_COLORS.at(box.classId % CLASS_COLORS.size());
        QPen pen(c, box.selected ? 3 : 2);
        p.setPen(pen);
        p.setBrush(QBrush(c.lighter(160)));
        p.setOpacity(0.25);
        p.drawRect(r);
        p.setOpacity(1.0);
        p.setPen(c);

        // 类别标签
        QString label = QString("%1").arg(box.classId);
        p.setFont(QFont("Arial", 10, QFont::Bold));
        QFontMetrics fm(p.font());
        QRect lb = fm.boundingRect(label);
        lb.adjust(-3, -1, 3, 1);
        lb.moveTopLeft(r.topLeft() - QPoint(0, lb.height() + 2));
        if (lb.top() >= 0) {
            p.setBrush(c);
            p.setPen(Qt::NoPen);
            p.setOpacity(0.85);
            p.drawRect(lb);
            p.setOpacity(1.0);
            p.setPen(Qt::white);
            p.drawText(lb.adjusted(2, 1, 0, 0), label);
        }
    }
}

void AnnotationScene::mousePressEvent(QMouseEvent *event)
{
    if (m_image.isNull()) return;
    if (event->button() == Qt::LeftButton) {
        // 检查是否点中已有框
        int hitIndex = -1;
        for (int i = m_boxes.size() - 1; i >= 0; --i) {
            const BBoxData &box = m_boxes.at(i);
            QRect r(m_offset.x() + qRound(box.x * m_imgW * m_scale),
                    m_offset.y() + qRound(box.y * m_imgH * m_scale),
                    qRound(box.w * m_imgW * m_scale),
                    qRound(box.h * m_imgH * m_scale));
            if (r.contains(event->pos())) { hitIndex = i; break; }
        }
        if (hitIndex >= 0) {
            // 选中框，取消选择其他
            pushHistory();
            for (auto &b : m_boxes) b.selected = false;
            m_boxes[hitIndex].selected = true;
            m_movingBox = true;
            m_movingIndex = hitIndex;
            m_dragStart = event->pos();
            update();
            emit boxSelected(m_boxes.at(hitIndex));
        } else {
            // 开始绘制新框
            pushHistory();
            for (auto &b : m_boxes) b.selected = false;
            m_drawing = true;
            m_drawStart = event->pos();
            m_drawEnd = event->pos();
        }
    } else if (event->button() == Qt::RightButton) {
        // 右键删除命中的框
        int hitIndex = -1;
        for (int i = m_boxes.size() - 1; i >= 0; --i) {
            const BBoxData &box = m_boxes.at(i);
            QRect r(m_offset.x() + qRound(box.x * m_imgW * m_scale),
                    m_offset.y() + qRound(box.y * m_imgH * m_scale),
                    qRound(box.w * m_imgW * m_scale),
                    qRound(box.h * m_imgH * m_scale));
            if (r.contains(event->pos())) { hitIndex = i; break; }
        }
        if (hitIndex >= 0) {
            pushHistory();
            m_boxes.removeAt(hitIndex);
            update();
            emit boxCountChanged(m_boxes.size());
        }
    } else if (event->button() == Qt::MiddleButton) {
        m_panning = true;
        m_dragStart = event->pos();
        setCursor(Qt::SizeAllCursor);
    }
}

void AnnotationScene::mouseMoveEvent(QMouseEvent *event)
{
    if (m_image.isNull()) return;

    // 显示坐标
    if (m_imgW > 0 && m_imgH > 0) {
        double ix = (event->pos().x() - m_offset.x()) / m_scale;
        double iy = (event->pos().y() - m_offset.y()) / m_scale;
        if (ix >= 0 && ix < m_imgW && iy >= 0 && iy < m_imgH) {
            emit mouseMoved(QString("X: %1  Y: %2  |  图像: %3 x %4")
                                .arg(int(ix)).arg(int(iy)).arg(m_imgW).arg(m_imgH));
        } else {
            emit mouseMoved(QString("X: -  Y: -  |  图像: %1 x %2").arg(m_imgW).arg(m_imgH));
        }
    }

    if (m_panning) {
        m_offset += (event->pos() - m_dragStart);
        m_dragStart = event->pos();
        update();
    } else if (m_movingBox && m_movingIndex >= 0 && m_movingIndex < m_boxes.size()) {
        QPoint delta = event->pos() - m_dragStart;
        m_dragStart = event->pos();

        BBoxData &box = m_boxes[m_movingIndex];
        box.px += delta.x() / m_scale;
        box.py += delta.y() / m_scale;
        syncBoxGeometry(box);

        emit boxSelected(box);
        update();
    } else if (m_drawing) {
        m_drawEnd = event->pos();
        update();
    }
}

void AnnotationScene::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_drawing) {
        m_drawing = false;
        QRect r(m_drawStart, m_drawEnd);
        if (r.width() > 5 && r.height() > 5) {
            BBoxData box;
            box.classId = m_curClassId;
            box.xmin = r.left();
            box.ymin = r.top();
            box.xmax = r.right();
            box.ymax = r.bottom();

            // 限制在图像范围内
            box.xmin = qBound(m_offset.x(), box.xmin, m_offset.x() + int(m_imgW * m_scale));
            box.ymin = qBound(m_offset.y(), box.ymin, m_offset.y() + int(m_imgH * m_scale));
            box.xmax = qBound(m_offset.x(), box.xmax, m_offset.x() + int(m_imgW * m_scale));
            box.ymax = qBound(m_offset.y(), box.ymax, m_offset.y() + int(m_imgH * m_scale));

            // 转为像素坐标（相对于图像左上角）
            box.px = (box.xmin - m_offset.x()) / m_scale;
            box.py = (box.ymin - m_offset.y()) / m_scale;
            box.pw = (box.xmax - box.xmin) / m_scale;
            box.ph = (box.ymax - box.ymin) / m_scale;

            // 归一化为 YOLO 格式
            box.x  = box.px / m_imgW;
            box.y  = box.py / m_imgH;
            box.w  = box.pw / m_imgW;
            box.h  = box.ph / m_imgH;
            box.xmin = qRound(box.px);
            box.ymin = qRound(box.py);
            box.xmax = qRound(box.px + box.pw);
            box.ymax = qRound(box.py + box.ph);

            m_boxes.append(box);
            emit boxCountChanged(m_boxes.size());
        }
        update();
    } else if (event->button() == Qt::MiddleButton) {
        m_panning = false;
        setCursor(Qt::CrossCursor);
    } else if (event->button() == Qt::LeftButton) {
        m_movingBox = false;
        m_movingIndex = -1;
    }
}

bool AnnotationScene::hitTest(const QPoint &pt, BBoxData &outBox) const
{
    for (const BBoxData &box : m_boxes) {
        QRect r(m_offset.x() + qRound(box.x * m_imgW * m_scale),
                m_offset.y() + qRound(box.y * m_imgH * m_scale),
                qRound(box.w * m_imgW * m_scale),
                qRound(box.h * m_imgH * m_scale));
        if (r.contains(pt)) {
            outBox = box;
            return true;
        }
    }
    return false;
}

// ============================================================
//  标注格式保存
// ============================================================

void AnnotationScene::saveAsYolo(const QString &txtPath, int imgW, int imgH)
{
    QFile f(txtPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QTextStream out(&f);
    out.setEncoding(QStringConverter::Utf8);
    for (const BBoxData &box : m_boxes) {
        // YOLO 格式: class_id x_center y_center width height (归一化)
        double cx = box.x + box.w / 2.0;
        double cy = box.y + box.h / 2.0;
        out << box.classId << " "
            << QString::number(cx, 'f', 6) << " "
            << QString::number(cy, 'f', 6) << " "
            << QString::number(box.w, 'f', 6) << " "
            << QString::number(box.h, 'f', 6) << "\n";
    }
    f.close();
}

void AnnotationScene::saveAsVoc(const QString &xmlPath, int imgW, int imgH)
{
    QFile f(xmlPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QXmlStreamWriter xml(&f);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    xml.writeStartElement("annotation");
    xml.writeTextElement("folder", QFileInfo(m_imgPath).absoluteDir().dirName());
    xml.writeTextElement("filename", QFileInfo(m_imgPath).fileName());
    xml.writeStartElement("size");
    xml.writeTextElement("width",  QString::number(imgW));
    xml.writeTextElement("height", QString::number(imgH));
    xml.writeTextElement("depth",  "3");
    xml.writeEndElement(); // size
    for (const BBoxData &box : m_boxes) {
        xml.writeStartElement("object");
        xml.writeTextElement("name",  QString::number(box.classId));
        xml.writeTextElement("difficult", "0");
        xml.writeStartElement("bndbox");
        xml.writeTextElement("xmin", QString::number(int(box.x * imgW)));
        xml.writeTextElement("ymin", QString::number(int(box.y * imgH)));
        xml.writeTextElement("xmax", QString::number(int((box.x + box.w) * imgW)));
        xml.writeTextElement("ymax", QString::number(int((box.y + box.h) * imgH)));
        xml.writeEndElement(); // bndbox
        xml.writeEndElement(); // object
    }
    xml.writeEndElement(); // annotation
    xml.writeEndDocument();
    f.close();
}

void AnnotationScene::saveAsCoco(const QString &jsonPath, int imgW, int imgH)
{
    QJsonObject coco;
    coco["info"]     = QJsonObject{{"description", "Exported from Annotation Tool"}};
    coco["licenses"] = QJsonArray();
    coco["images"]   = QJsonArray{
        QJsonObject{
            {"id", 1},
            {"file_name", QFileInfo(m_imgPath).fileName()},
            {"width", imgW},
            {"height", imgH}
        }
    };

    QJsonArray annotations;
    int annId = 1;
    for (const BBoxData &box : m_boxes) {
        double x = box.x * imgW;
        double y = box.y * imgH;
        double w = box.w * imgW;
        double h = box.h * imgH;
        annotations.append(QJsonObject{
            {"id", annId++},
            {"image_id", 1},
            {"category_id", box.classId},
            {"bbox", QJsonArray{x, y, w, h}},
            {"area", w * h},
            {"iscrowd", 0}
        });
    }
    coco["annotations"] = annotations;
    coco["categories"]  = QJsonArray{
        QJsonObject{{"id", 0}, {"name", "default"}, {"supercategory", "none"}}
    };

    QFile f(jsonPath);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(coco).toJson(QJsonDocument::Indented));
    f.close();
}

void AnnotationScene::loadYoloAnnotations(const QString &txtPath, int imgW, int imgH)
{
    QFile f(txtPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;
    QTextStream in(&f);
    in.setEncoding(QStringConverter::Utf8);
    while (!in.atEnd()) {
        QString line = in.readLine().trimmed();
        if (line.isEmpty()) continue;
        QStringList parts = line.split(' ', Qt::SkipEmptyParts);
        if (parts.size() < 5) continue;
        BBoxData box;
        box.classId = parts[0].toInt();
        box.x  = parts[1].toDouble();
        box.y  = parts[2].toDouble();
        box.w  = parts[3].toDouble();
        box.h  = parts[4].toDouble();
        // 像素坐标
        box.px = (box.x - box.w / 2.0) * imgW;
        box.py = (box.y - box.h / 2.0) * imgH;
        box.pw = box.w * imgW;
        box.ph = box.h * imgH;
        // 带边框的像素矩形（相对图像左上角）
        box.xmin = int(box.px - box.pw / 2.0);
        box.ymin = int(box.py - box.ph / 2.0);
        box.xmax = int(box.px + box.pw / 2.0);
        box.ymax = int(box.py + box.ph / 2.0);
        m_boxes.append(box);
    }
    f.close();
    emit boxCountChanged(m_boxes.size());
}
