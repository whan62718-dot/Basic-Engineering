#ifndef ANNOTATION_H
#define ANNOTATION_H

#include <QWidget>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPoint>
#include <QRect>
#include <QImage>
#include <QPainter>
#include <QPen>
#include <QBrush>
#include <QColor>
#include <QVector>
#include <QList>
#include <QString>
#include <QFileInfo>
#include <QMap>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>

/**
 * @brief BBoxData — 单个标注框的数据结构
 */
struct BBoxData {
    int    classId;   // 类别索引
    double x, y, w, h;  // YOLO 归一化坐标（0~1）
    double px, py, pw, ph; // 像素坐标（原始图像尺寸）

    // 用于 VOC/COCO 的像素矩形
    int xmin, ymin, xmax, ymax;

    bool selected = false;

    BBoxData() : classId(0), x(0), y(0), w(0), h(0),
                 px(0), py(0), pw(0), ph(0),
                 xmin(0), ymin(0), xmax(0), ymax(0) {}

    bool operator==(const BBoxData &other) const {
        return classId == other.classId &&
               x == other.x && y == other.y && w == other.w && h == other.h &&
               px == other.px && py == other.py && pw == other.pw && ph == other.ph &&
               xmin == other.xmin && ymin == other.ymin &&
               xmax == other.xmax && ymax == other.ymax;
    }
};

/**
 * @brief AnnotationScene — 标注画布（支持鼠标绘制矩形框）
 *
 * 功能：
 * - 显示图像（自动缩放适应窗口）
 * - 鼠标按下 → 拖拽 → 松开，绘制矩形框
 * - 在已有框上右键可删除
 * - 滚轮缩放，拖拽平移
 */
class AnnotationScene : public QWidget
{
    Q_OBJECT

public:
    explicit AnnotationScene(QWidget *parent = nullptr);
    ~AnnotationScene() override;

    // 加载图像（会自动清空已有标注）
    void loadImage(const QString &filePath);

    // 获取/设置当前选中类别
    int  currentClassId() const { return m_curClassId; }
    void setCurrentClassId(int id) { m_curClassId = id; }

    // 获取当前图像路径
    QString currentImagePath() const { return m_imgPath; }

    // 获取图像尺寸
    int imageWidth()  const { return m_imgW; }
    int imageHeight() const { return m_imgH; }

    // 获取该图像所有标注框
    QList<BBoxData> &boxes() { return m_boxes; }

    // 重置缩放以适应窗口（公开供外部调用）
    void fitToWindow() { updateScale(); update(); }

    // 缩放操作
    void zoomIn()  { m_scale = qMin(m_scale * 1.2, 20.0); update(); }
    void zoomOut() { m_scale = qMax(m_scale / 1.2, 0.05); update(); }

    // 加载已有标注（YOLO 格式，传入图像尺寸）
    void loadYoloAnnotations(const QString &txtPath, int imgW, int imgH);

    // 导出为 YOLO / VOC / COCO 格式
    void saveAsYolo(const QString &txtPath, int imgW, int imgH);
    void saveAsVoc(const QString &xmlPath, int imgW, int imgH);
    void saveAsCoco(const QString &jsonPath, int imgW, int imgH);

    // 撤销
    void undo() { if (!m_history.isEmpty()) m_boxes = m_history.takeLast(); update(); }

    // 清空所有框
    void clearBoxes();

    // 刷新显示
    void refresh();

signals:
    void boxSelected(const BBoxData &box);        // 选中某个框
    void boxCountChanged(int count);             // 框数量变化
    void mouseMoved(const QString &coords);      // 鼠标坐标变化

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void syncBoxGeometry(BBoxData &box);
    void drawBoxes(QPainter &p);
    void updateScale();
    QRect toImageRect(const QRect &widgetRect) const;
    QRect toWidgetRect(const QRect &imgRect) const;
    bool hitTest(const QPoint &pt, BBoxData &outBox) const;
    void pushHistory() { m_history.append(m_boxes); if (m_history.size() > 50) m_history.removeFirst(); }

    QImage  m_image;
    QString m_imgPath;
    int     m_imgW = 0, m_imgH = 0;

    QList<BBoxData> m_boxes;
    QList<QList<BBoxData>> m_history;  // 撤销栈

    int   m_curClassId = 0;
    bool  m_drawing    = false;
    QPoint m_drawStart, m_drawEnd;
    bool   m_movingBox = false;
    int    m_movingIndex = -1;

    // 视图缩放/平移
    double m_scale = 1.0;
    QPoint m_offset{0, 0};
    QPoint m_dragStart{0, 0};
    bool   m_panning = false;

    static const QVector<QColor> CLASS_COLORS;
};

#endif // ANNOTATION_H
