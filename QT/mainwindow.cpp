#include "mainwindow.h"
#include "./ui_mainwindow.h"

#include <QFileDialog>
#include <QMessageBox>
#include <QTextCursor>
#include <QRegularExpression>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QTextStream>
#include <QDateTime>
#include <QDesktopServices>
#include <QUrl>
#include <QScrollBar>
#include <QDirIterator>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QXmlStreamWriter>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QtMath>

namespace {
QString bundledScriptPath(const QString &fileName)
{
    const QString besideWorkingDirectory = QDir::current().filePath(fileName);
    if (QFileInfo::exists(besideWorkingDirectory)) return besideWorkingDirectory;

    const QString besideExecutable = QDir(QCoreApplication::applicationDirPath()).filePath(fileName);
    if (QFileInfo::exists(besideExecutable)) return besideExecutable;
    return QString();
}

bool runPythonSqliteCommand(const QString &dbPath, const QString &payloadJson, QString *errorOut = nullptr)
{
    const QString program = "python";
    const QString script =
        "import base64, json, sqlite3, sys\n"
        "db_path = sys.argv[1]\n"
        "payload = json.loads(base64.b64decode(sys.argv[2]).decode('utf-8'))\n"
        "conn = sqlite3.connect(db_path)\n"
        "cur = conn.cursor()\n"
        "cur.execute('CREATE TABLE IF NOT EXISTS training_runs (id INTEGER PRIMARY KEY AUTOINCREMENT, created_at TEXT NOT NULL, dataset_path TEXT, model_name TEXT, best_model_path TEXT, map50 REAL, map50_95 REAL, duration_sec INTEGER)')\n"
        "cur.execute('CREATE TABLE IF NOT EXISTS inference_runs (id INTEGER PRIMARY KEY AUTOINCREMENT, created_at TEXT NOT NULL, model_path TEXT, image_path TEXT, detection_count INTEGER, inference_time_ms REAL, detections_json TEXT)')\n"
        "if payload.get('type') == 'training':\n"
        "    cur.execute('INSERT INTO training_runs (created_at, dataset_path, model_name, best_model_path, map50, map50_95, duration_sec) VALUES (?, ?, ?, ?, ?, ?, ?)', (payload['created_at'], payload['dataset_path'], payload['model_name'], payload['best_model_path'], payload['map50'], payload['map50_95'], payload['duration_sec']))\n"
        "elif payload.get('type') == 'inference':\n"
        "    cur.execute('INSERT INTO inference_runs (created_at, model_path, image_path, detection_count, inference_time_ms, detections_json) VALUES (?, ?, ?, ?, ?, ?)', (payload['created_at'], payload['model_path'], payload['image_path'], payload['detection_count'], payload['inference_time_ms'], payload['detections_json']))\n"
        "conn.commit()\n"
        "conn.close()\n";

    QProcess proc;
    proc.start(program, {
        "-c",
        script,
        QDir::toNativeSeparators(dbPath),
        QString::fromLatin1(payloadJson.toUtf8().toBase64())
    });

    if (!proc.waitForFinished(8000)) {
        if (errorOut) *errorOut = proc.errorString();
        return false;
    }

    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        if (errorOut) {
            *errorOut = QString::fromUtf8(proc.readAllStandardError());
            if (errorOut->trimmed().isEmpty())
                *errorOut = QString::fromUtf8(proc.readAllStandardOutput());
        }
        return false;
    }

    return true;
}
}

// ============================================================
//  构造 / 析构
// ============================================================

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_process(new QProcess(this))
    , m_timer(new QTimer(this))
    , m_isTraining(false)
    , m_currentEpoch(0)
    , m_totalEpochs(0)
    , m_lastMap50(0.0)
    , m_lastMap50_95(0.0)
    , m_annScene(new AnnotationScene(this))
    , m_annCurrentIdx(-1)
    , m_syncingAnnClass(false)
    , m_quantProcess(new QProcess(this))
    , m_isQuantizing(false)
    , m_isInferring(false)
    , m_inferProcess(new QProcess(this))
{
    ui->setupUi(this);
    setWindowTitle("目标检测标注与训练工具 v2.0");
    resize(1200, 800);

    // ── 训练初始化 ──────────────────────────────────────────────
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyReadStandardOutput,
            this,      &MainWindow::onProcessReadyRead);
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this,      &MainWindow::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred,
            this,      &MainWindow::onProcessError);
    connect(m_timer, &QTimer::timeout, this, &MainWindow::onTimerTick);

    statusBar()->showMessage("就绪");
    ui->spinBox_epochs->setValue(50);
    ui->spinBox_batch->setValue(16);
    ui->comboBox_imgsize->setCurrentText("640");
    ui->comboBox_device->setCurrentIndex(0);
    ui->comboBox_model->clear();
    ui->comboBox_model->addItems(QStringList() << "YOLOv5s" << "YOLOv5m" << "YOLOv8n" << "YOLOv8s");
    ui->label_map_info->setText("mAP: -");
    resetTrainingMetricsChart();
    if (ui->lineEdit_script->text().trimmed().isEmpty())
        ui->lineEdit_script->setText(bundledScriptPath("train.py"));
    appendLog("<span style='color:#5c6370;'>[系统] 目标检测标注与训练工具 v2.0 启动成功</span>");
    appendLog("<span style='color:#5c6370;'>[提示] 训练管理：请先选择数据集并配置参数；标注工具：请切换到「图像标注」标签页</span>");

    // ── 标注初始化 ──────────────────────────────────────────────
    // 将 AnnotationScene 替换占位 QLabel
    delete ui->label_ann_canvas;
    ui->scrollAreaWidgetContents_ann->layout()->addWidget(m_annScene);
    m_annScene->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    // 确保 ScrollArea 和内容 widget 有初始最小尺寸
    ui->scrollArea_ann->setMinimumSize(640, 480);
    ui->scrollAreaWidgetContents_ann->setMinimumSize(640, 480);
    m_annScene->setMinimumSize(640, 480);

    connect(m_annScene, &AnnotationScene::boxSelected,
            this,       &MainWindow::onAnnotationBoxSelected);
    connect(m_annScene, &AnnotationScene::boxCountChanged,
            this,        &MainWindow::onAnnotationBoxCountChanged);
    connect(m_annScene, &AnnotationScene::mouseMoved,
            this,        &MainWindow::onAnnotationMouseMoved);

    addDefaultClasses();

    // ── 量化推理初始化 ──────────────────────────────────────────
    m_quantProcess->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_quantProcess, &QProcess::readyReadStandardOutput,
            this,           &MainWindow::onQuantProcessReadyRead);
    connect(m_quantProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this,            &MainWindow::onQuantProcessFinished);
    connect(m_quantProcess, &QProcess::errorOccurred,
            this,            &MainWindow::onQuantProcessError);

    m_inferProcess->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_inferProcess, &QProcess::readyReadStandardOutput,
            this,            &MainWindow::onInferProcessReadyRead);
    connect(m_inferProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this,             &MainWindow::onInferProcessFinished);

    // 初始化量化推理标签页的默认值
    ui->comboBox_quant_type->setCurrentIndex(0);  // INT8 (PTQ)
    ui->comboBox_quant_imgsize->setCurrentText("640");
    ui->comboBox_quant_device->setCurrentIndex(0);  // CPU
    ui->spinBox_quant_calib_size->setValue(100);
    ui->spinBox_quant_calib_batch->setValue(8);

    m_resultDbPath = QDir(QCoreApplication::applicationDirPath()).filePath("app_results.sqlite");
    initResultDatabase();
    appendLog("<span style='color:#5c6370;'>[系统] 量化推理模块已就绪</span>");
}

MainWindow::~MainWindow()
{
    if (m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(3000);
    }
    if (m_quantProcess->state() != QProcess::NotRunning) {
        m_quantProcess->kill();
        m_quantProcess->waitForFinished(3000);
    }
    if (m_inferProcess->state() != QProcess::NotRunning) {
        m_inferProcess->kill();
        m_inferProcess->waitForFinished(3000);
    }
    delete ui;
}

// ============================================================
//  训练槽函数（保留原有实现）
// ============================================================

void MainWindow::on_pushButton_select_clicked()
{
    QString dir = QFileDialog::getExistingDirectory(
        this, "选择数据集文件夹", ui->lineEdit_path->text());
    if (!dir.isEmpty()) selectDatasetDir(dir, false);
}

void MainWindow::on_pushButton_select_val_clicked()
{
    QString dir = QFileDialog::getExistingDirectory(
        this, "选择验证集文件夹", ui->lineEdit_val_path->text());
    if (!dir.isEmpty()) selectDatasetDir(dir, true);
}

void MainWindow::on_action_open_dataset_triggered() { on_pushButton_select_clicked(); }

void MainWindow::on_pushButton_script_clicked()
{
    QString file = QFileDialog::getOpenFileName(
        this, "选择训练脚本", ui->lineEdit_script->text(),
        "Python 脚本 (*.py);;所有文件 (*.*)");
    if (!file.isEmpty()) {
        ui->lineEdit_script->setText(QDir::toNativeSeparators(file));
        statusBar()->showMessage("训练脚本已更新：" + file);
    }
}

void MainWindow::on_pushButton_start_clicked()
{
    QString trainPath = ui->lineEdit_path->text().trimmed();
    QString valPath = ui->lineEdit_val_path->text().trimmed();

    if (trainPath.isEmpty()) {
        QMessageBox::warning(this, "缺少数据集", "请先选择数据集文件夹！");
        return;
    }
    if (!QDir(trainPath).exists()) {
        QMessageBox::warning(this, "路径无效", "训练集路径不存在：\n" + trainPath);
        return;
    }
    if (!valPath.isEmpty() && !QDir(valPath).exists()) {
        QMessageBox::warning(this, "路径无效", "验证集路径不存在：\n" + valPath);
        return;
    }
    QString scriptPath = ui->lineEdit_script->text().trimmed();
    if (scriptPath.isEmpty()) {
        QMessageBox::warning(this, "缺少脚本", "请指定训练脚本路径！");
        return;
    }

    bool ok; double lr = ui->lineEdit_lr->text().trimmed().toDouble(&ok);
    if (!ok || lr <= 0 || lr >= 1) {
        QMessageBox::warning(this, "参数错误", "学习率应为 (0, 1) 区间内的小数，例如 0.001");
        return;
    }

    m_totalEpochs  = ui->spinBox_epochs->value();
    m_currentEpoch = 0;
    m_lastMap50 = 0.0;
    m_lastMap50_95 = 0.0;
    m_lastBestModelPath.clear();
    m_clsLossHistory.clear();
    m_mapHistory.clear();
    setTrainingState(true);

    ui->textEdit_log->clear();
    ui->progressBar->setValue(0);
    ui->progressBar_epoch->setValue(0);
    ui->label_progress_pct->setText("0%");
    ui->label_epoch_pct->setText("0%");
    ui->label_epoch_info->setText(QString("Epoch：0 / %1").arg(m_totalEpochs));
    ui->label_loss_info->setText("cls_loss：-");
    ui->label_map_info->setText("mAP：-");

    appendLog(QString("<span style='color:#e5c07b;'>[%1] 启动训练任务...</span>")
                  .arg(QDateTime::currentDateTime().toString("hh:mm:ss")));
    appendLog(QString("<span style='color:#98c379;'>  模型：%1  |  Epochs：%2  |  LR：%3  |  Batch：%4</span>")
                  .arg(ui->comboBox_model->currentText()).arg(m_totalEpochs)
                  .arg(ui->lineEdit_lr->text()).arg(ui->spinBox_batch->value()));
    appendLog(QString("<span style='color:#98c379;'>  训练集：%1</span>").arg(trainPath));
    appendLog(QString("<span style='color:#98c379;'>  验证集：%1</span>")
                  .arg(valPath.isEmpty() ? "未单独指定（回退到训练集）" : valPath));
    appendLog("<span style='color:#5c6370;'>──────────────────────────────────────</span>");

    updateTrainingMetricsChart();
    m_elapsedTimer.start();
    m_timer->start(1000);

    QStringList args;
    args << scriptPath
         << "--train_path" << trainPath
         << "--epochs"     << QString::number(ui->spinBox_epochs->value())
         << "--lr"         << ui->lineEdit_lr->text()
         << "--batch_size" << QString::number(ui->spinBox_batch->value())
         << "--model"      << ui->comboBox_model->currentText()
         << "--img_size"   << ui->comboBox_imgsize->currentText()
         << "--device"     << (ui->comboBox_device->currentIndex() == 0 ? "cpu" : "cuda");

    if (!valPath.isEmpty()) {
        args << "--val_path" << valPath;
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUTF8", "1");
    m_process->setProcessEnvironment(env);
    m_process->start("python", args);

    if (!m_process->waitForStarted(5000)) {
        setTrainingState(false);
        m_timer->stop();
        appendLog("<span style='color:#e06c75;'>[错误] 无法启动 Python 解释器，请检查环境变量。</span>");
        QMessageBox::critical(this, "启动失败", "无法启动 Python 解释器。\n请确认 Python 已安装并加入 PATH。");
    } else {
        statusBar()->showMessage("训练进行中...");
    }
}

void MainWindow::on_action_start_train_triggered()
{
    if (!m_isTraining) on_pushButton_start_clicked();
}

void MainWindow::on_pushButton_stop_clicked()
{
    if (m_process->state() == QProcess::NotRunning) return;
    int ret = QMessageBox::question(this, "确认停止", "确定要停止当前训练任务吗？",
                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (ret != QMessageBox::Yes) return;
    m_timer->stop();
    m_process->kill();
    appendLog("<span style='color:#e06c75;'>[系统] 用户手动停止了训练。</span>");
    setTrainingState(false);
}

void MainWindow::on_action_stop_train_triggered()
{
    if (m_isTraining) on_pushButton_stop_clicked();
}

void MainWindow::on_pushButton_clear_log_clicked()
{
    ui->textEdit_log->clear();
    appendLog("<span style='color:#5c6370;'>[系统] 日志已清空</span>");
}

void MainWindow::on_pushButton_save_log_clicked() { on_action_save_log_triggered(); }

void MainWindow::on_action_save_log_triggered()
{
    QString fileName = QFileDialog::getSaveFileName(
        this, "保存日志文件",
        QDir::homePath() + "/train_log_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".txt",
        "文本文件 (*.txt);;所有文件 (*.*)");
    if (fileName.isEmpty()) return;
    QFile f(fileName);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&f); out.setEncoding(QStringConverter::Utf8);
        out << ui->textEdit_log->toPlainText();
        f.close();
        statusBar()->showMessage("日志已保存：" + fileName, 4000);
    } else {
        QMessageBox::warning(this, "保存失败", "无法写入文件。");
    }
}

void MainWindow::on_action_exit_triggered() { close(); }

void MainWindow::on_action_about_triggered()
{
    QMessageBox::about(this, "关于",
        "<h3>目标检测标注与训练工具 v2.0</h3>"
        "<p>整合图像标注 + 模型训练管理</p>"
        "<p>标注格式：YOLO (.txt) / VOC (.xml) / COCO (.json)</p>"
        "<p>训练协议：PROGRESS / EPOCH / LOSS / MAP / TRAIN_DONE</p>");
}

void MainWindow::onProcessReadyRead()
{
    QByteArray raw = m_process->readAllStandardOutput();
    QString output = QString::fromUtf8(raw);
    QStringList lines = output.split(QRegularExpression("[\r\n]+"), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        parseOutputLine(trimmed);
    }
}

void MainWindow::onProcessFinished(int exitCode, QProcess::ExitStatus status)
{
    m_timer->stop();
    setTrainingState(false);
    if (status == QProcess::CrashExit) {
        appendLog("<br><span style='color:#e06c75;font-weight:bold;'>[系统] 训练进程异常崩溃！</span>");
    } else if (exitCode != 0) {
        appendLog(QString("<br><span style='color:#e06c75;font-weight:bold;'>[系统] 训练脚本以错误码 %1 退出。</span>").arg(exitCode));
    }
}

void MainWindow::onProcessError(QProcess::ProcessError error)
{
    Q_UNUSED(error)
    m_timer->stop();
    setTrainingState(false);
    appendLog(QString("<span style='color:#e06c75;'>[进程错误] %1</span>").arg(m_process->errorString()));
}

void MainWindow::onTimerTick()
{
    ui->label_time_info->setText("用时：" + formatElapsed());
}

// ============================================================
//  标注槽函数
// ============================================================

void MainWindow::on_action_open_ann_folder_triggered()
{
    QString dir = QFileDialog::getExistingDirectory(this, "选择图片文件夹");
    if (!dir.isEmpty()) loadAnnotationFolder(dir);
}

void MainWindow::on_pushButton_ann_open_clicked()
{
    QString dir = QFileDialog::getExistingDirectory(this, "选择图片文件夹",
                                                     m_annFolder.isEmpty() ? "." : m_annFolder);
    if (!dir.isEmpty()) loadAnnotationFolder(dir);
}

void MainWindow::loadAnnotationFolder(const QString &dir)
{
    m_annFolder = dir;
    ui->label_ann_folder->setText(QFileInfo(dir).fileName());

    m_annImageFiles.clear();
    m_annCache.clear();
    // 同时匹配大小写扩展名
    QStringList filters = {"*.jpg", "*.jpeg", "*.JPG", "*.JPEG",
                           "*.png", "*.PNG",
                           "*.bmp", "*.BMP",
                           "*.tif", "*.tiff", "*.TIF", "*.TIFF"};
    QDirIterator it(dir, filters, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        m_annImageFiles << it.next();
    }

    if (m_annImageFiles.isEmpty()) {
        ui->listWidget_images->clear();
        ui->label_ann_imgname->setText("未找到图片");
        QMessageBox::information(this, "提示", "该文件夹中没有找到图片文件。\n支持格式：jpg / png / bmp / tif");
        return;
    }

    ui->listWidget_images->clear();
    for (const QString &f : qAsConst(m_annImageFiles)) {
        ui->listWidget_images->addItem(QFileInfo(f).fileName());
    }

    // 自动加载第一张（禁止重复加载）
    m_annCurrentIdx = -1;
    loadAnnotationImage(0);
    statusBar()->showMessage(QString("已加载 %1 张图片").arg(m_annImageFiles.size()));
}

void MainWindow::loadAnnotationImage(int idx)
{
    if (idx < 0 || idx >= m_annImageFiles.size()) return;
    // 防止 currentRowChanged 信号重复触发
    if (idx == m_annCurrentIdx && !m_annScene->currentImagePath().isEmpty()) return;
    if (m_annCurrentIdx >= 0 && m_annCurrentIdx < m_annImageFiles.size())
        m_annCache[m_annImageFiles[m_annCurrentIdx]] = m_annScene->boxes();
    m_annCurrentIdx = idx;
    const QString &path = m_annImageFiles[idx];

    // 恢复缓存的标注（如果有）
    if (m_annCache.contains(path)) {
        m_annScene->loadImage(path);
        m_annScene->boxes() = m_annCache[path];
        // 更新像素坐标（因为 m_annScene 内部会从0开始）
    } else {
        m_annScene->loadImage(path);
        // 尝试加载同名 .txt（YOLO格式）
        QString txtPath = path;
        txtPath.replace(QRegularExpression("\\.(jpg|jpeg|png|bmp|tiff?)$",
                                          QRegularExpression::CaseInsensitiveOption), ".txt");
        if (QFile::exists(txtPath)) {
            m_annScene->loadYoloAnnotations(txtPath, m_annScene->imageWidth(), m_annScene->imageHeight());
        }
    }

    ui->label_ann_imgname->setText(QFileInfo(path).fileName());
    refreshAnnotationBoxList();
    m_annScene->refresh();

    ui->pushButton_ann_prev->setEnabled(idx > 0);
    ui->pushButton_ann_next->setEnabled(idx < m_annImageFiles.size() - 1);
}

void MainWindow::on_listWidget_images_currentRowChanged(int row)
{
    if (row >= 0) loadAnnotationImage(row);
}

void MainWindow::on_pushButton_ann_prev_clicked()
{
    if (m_annCurrentIdx > 0) {
        m_annCurrentIdx--;
        ui->listWidget_images->setCurrentRow(m_annCurrentIdx);
    }
}

void MainWindow::on_pushButton_ann_next_clicked()
{
    if (m_annCurrentIdx < m_annImageFiles.size() - 1) {
        m_annCurrentIdx++;
        ui->listWidget_images->setCurrentRow(m_annCurrentIdx);
    }
}

void MainWindow::on_pushButton_ann_zoom_in_clicked()  { m_annScene->zoomIn(); }
void MainWindow::on_pushButton_ann_zoom_out_clicked() { m_annScene->zoomOut(); }

void MainWindow::on_pushButton_ann_fit_clicked()
{
    m_annScene->fitToWindow();
}

void MainWindow::addDefaultClasses()
{
    ui->listWidget_classes->clear();
    ui->comboBox_ann_class->clear();
    QStringList defaults = {"bird"};
    for (const QString &c : defaults) {
        ui->listWidget_classes->addItem(c);
        ui->comboBox_ann_class->addItem(c);
    }
    if (ui->listWidget_classes->count() > 0) {
        ui->listWidget_classes->setCurrentRow(0);
    }
}

void MainWindow::on_pushButton_ann_add_class_clicked()
{
    QString name = ui->lineEdit_ann_class->text().trimmed();
    if (name.isEmpty()) return;
    ui->listWidget_classes->addItem(name);
    ui->comboBox_ann_class->addItem(name);
    ui->lineEdit_ann_class->clear();
    ui->lineEdit_ann_class->setFocus();
}

void MainWindow::on_pushButton_ann_del_class_clicked()
{
    int row = ui->listWidget_classes->currentRow();
    if (row >= 0) {
        delete ui->listWidget_classes->takeItem(row);
        ui->comboBox_ann_class->removeItem(row);
    }
}

void MainWindow::on_listWidget_classes_currentRowChanged(int row)
{
    if (row >= 0) {
        m_annScene->setCurrentClassId(row);
        if (ui->comboBox_ann_class->count() > row) {
            ui->comboBox_ann_class->setCurrentIndex(row);
        }
    }
}

void MainWindow::on_comboBox_ann_class_currentIndexChanged(int index)
{
    if (index < 0) return;

    m_annScene->setCurrentClassId(index);
    if (m_syncingAnnClass) return;

    QList<BBoxData> &boxes = m_annScene->boxes();
    bool changed = false;
    for (BBoxData &box : boxes) {
        if (!box.selected) continue;
        box.classId = index;
        changed = true;
    }

    if (changed) {
        m_annScene->refresh();
        refreshAnnotationBoxList();
        if (m_annCurrentIdx >= 0 && m_annCurrentIdx < m_annImageFiles.size()) {
            m_annCache[m_annImageFiles[m_annCurrentIdx]] = boxes;
        }
    }
}

void MainWindow::on_pushButton_ann_del_box_clicked()
{
    // 删除当前选中的框
    QList<BBoxData> &boxes = m_annScene->boxes();
    for (int i = boxes.size() - 1; i >= 0; --i) {
        if (boxes[i].selected) {
            boxes.removeAt(i);
        }
    }
    m_annScene->update();
    refreshAnnotationBoxList();
}

void MainWindow::on_pushButton_ann_undo_clicked()
{
    m_annScene->undo();
    refreshAnnotationBoxList();
}

void MainWindow::on_pushButton_ann_save_clicked()
{
    if (m_annCurrentIdx < 0 || m_annCurrentIdx >= m_annImageFiles.size()) {
        QMessageBox::warning(this, "提示", "请先加载一张图片。");
        return;
    }

    const QString &imgPath = m_annImageFiles[m_annCurrentIdx];
    int fmt = ui->comboBox_ann_format->currentIndex();
    int W = m_annScene->imageWidth(), H = m_annScene->imageHeight();

    // 同步缓存
    m_annCache[imgPath] = m_annScene->boxes();

    if (fmt == 0) {
        // YOLO
        QString txtPath = imgPath;
        txtPath.replace(QRegularExpression("\\.(jpg|jpeg|png|bmp|tiff?)$",
                                           QRegularExpression::CaseInsensitiveOption), ".txt");
        m_annScene->saveAsYolo(txtPath, W, H);
        statusBar()->showMessage("已保存 YOLO 标注：" + QFileInfo(txtPath).fileName(), 3000);
    } else if (fmt == 1) {
        // VOC
        QString xmlPath = imgPath;
        xmlPath.replace(QRegularExpression("\\.(jpg|jpeg|png|bmp|tiff?)$",
                                           QRegularExpression::CaseInsensitiveOption), ".xml");
        m_annScene->saveAsVoc(xmlPath, W, H);
        statusBar()->showMessage("已保存 VOC 标注：" + QFileInfo(xmlPath).fileName(), 3000);
    } else {
        // COCO
        QString jsonPath = m_annFolder + "/annotations.json";
        m_annScene->saveAsCoco(jsonPath, W, H);
        statusBar()->showMessage("已保存 COCO 标注到：" + jsonPath, 3000);
    }

    QMessageBox::information(this, "保存成功", "标注文件已保存。");
}

void MainWindow::on_pushButton_ann_save_all_clicked()
{
    if (m_annImageFiles.isEmpty()) {
        QMessageBox::warning(this, "提示", "没有可保存的图片。");
        return;
    }

    int saved = 0;
    int fmt = ui->comboBox_ann_format->currentIndex();

    for (int i = 0; i < m_annImageFiles.size(); ++i) {
        const QString &imgPath = m_annImageFiles[i];
        if (!m_annCache.contains(imgPath)) continue;
        m_annScene->boxes() = m_annCache[imgPath];
        const QSize imageSize = QImageReader(imgPath).size();
        const int W = imageSize.width();
        const int H = imageSize.height();
        if (W <= 0 || H <= 0) continue;

        if (fmt == 0) {
            QString txtPath = imgPath;
            txtPath.replace(QRegularExpression("\\.(jpg|jpeg|png|bmp|tiff?)$",
                                               QRegularExpression::CaseInsensitiveOption), ".txt");
            m_annScene->saveAsYolo(txtPath, W, H);
        } else if (fmt == 1) {
            QString xmlPath = imgPath;
            xmlPath.replace(QRegularExpression("\\.(jpg|jpeg|png|bmp|tiff?)$",
                                               QRegularExpression::CaseInsensitiveOption), ".xml");
            m_annScene->saveAsVoc(xmlPath, W, H);
        } else {
            QString jsonPath = m_annFolder + "/annotations.json";
            m_annScene->saveAsCoco(jsonPath, W, H);
        }
        saved++;
    }

    statusBar()->showMessage(QString("已保存 %1 个文件的标注").arg(saved), 4000);
    QMessageBox::information(this, "保存完成", QString("共保存了 %1 个文件的标注。").arg(saved));
}

void MainWindow::onAnnotationBoxSelected(const BBoxData &box)
{
    ui->lineEdit_box_x->setText(QString::number(box.px, 'f', 1));
    ui->lineEdit_box_y->setText(QString::number(box.py, 'f', 1));
    ui->lineEdit_box_w->setText(QString::number(box.pw, 'f', 1));
    ui->lineEdit_box_h->setText(QString::number(box.ph, 'f', 1));
    if (ui->comboBox_ann_class->count() > box.classId) {
        m_syncingAnnClass = true;
        ui->comboBox_ann_class->setCurrentIndex(box.classId);
        m_syncingAnnClass = false;
    }
}

void MainWindow::onAnnotationBoxCountChanged(int count)
{
    ui->groupBox_ann_list->setTitle(QString("本图标注 (%1)").arg(count));
    // 同步缓存
    if (m_annCurrentIdx >= 0 && m_annCurrentIdx < m_annImageFiles.size()) {
        m_annCache[m_annImageFiles[m_annCurrentIdx]] = m_annScene->boxes();
    }
    refreshAnnotationBoxList();
}

void MainWindow::onAnnotationMouseMoved(const QString &coords)
{
    ui->label_ann_coords->setText(coords);
}

void MainWindow::refreshAnnotationBoxList()
{
    ui->listWidget_ann_boxes->clear();
    const QList<BBoxData> &boxes = m_annScene->boxes();
    int idx = 0;
    for (const BBoxData &box : boxes) {
        QString itemText = QString("#%1  cls:%2  [%3,%4 %5x%6]")
                               .arg(idx)
                               .arg(box.classId)
                               .arg(int(box.px)).arg(int(box.py))
                               .arg(int(box.pw)).arg(int(box.ph));
        QListWidgetItem *item = new QListWidgetItem(itemText);
        if (box.selected) item->setBackground(QColor("#3498db"));
        ui->listWidget_ann_boxes->addItem(item);
        idx++;
    }
}

// ============================================================
//  私有工具方法
// ============================================================

bool MainWindow::initResultDatabase()
{
    QJsonObject payload{{"type", "init"}};
    QString error;
    const bool ok = runPythonSqliteCommand(
        m_resultDbPath,
        QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)),
        &error);
    if (!ok) {
        appendLog(QString("<span style='color:#e06c75;'>[数据库] 初始化失败：%1</span>")
                      .arg(error.toHtmlEscaped()));
    }
    return ok;
}

void MainWindow::saveTrainingResult()
{
    QJsonObject payload{
        {"type", "training"},
        {"created_at", QDateTime::currentDateTime().toString(Qt::ISODate)},
        {"dataset_path",
            QString("train=%1; val=%2")
                .arg(ui->lineEdit_path->text().trimmed(),
                     ui->lineEdit_val_path->text().trimmed().isEmpty()
                        ? ui->lineEdit_path->text().trimmed()
                        : ui->lineEdit_val_path->text().trimmed())},
        {"model_name", ui->comboBox_model->currentText()},
        {"best_model_path", m_lastBestModelPath},
        {"map50", m_lastMap50},
        {"map50_95", m_lastMap50_95},
        {"duration_sec", int(m_elapsedTimer.elapsed() / 1000)}
    };

    QString error;
    if (!runPythonSqliteCommand(
            m_resultDbPath,
            QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)),
            &error)) {
        appendLog(QString("<span style='color:#e06c75;'>[数据库] 训练结果保存失败：%1</span>")
                      .arg(error.toHtmlEscaped()));
        return;
    }

    appendLog("<span style='color:#56b6c2;'>[数据库] 训练结果已保存到 app_results.sqlite</span>");
}

void MainWindow::saveInferenceResult(const QJsonObject &root)
{
    const QJsonArray detections = root.value("detections").toArray();
    QJsonObject payload{
        {"type", "inference"},
        {"created_at", QDateTime::currentDateTime().toString(Qt::ISODate)},
        {"model_path", ui->lineEdit_infer_model->text().trimmed()},
        {"image_path", root.value("image_path").toString()},
        {"detection_count", detections.size()},
        {"inference_time_ms", root.value("inference_time_ms").toDouble()},
        {"detections_json", QString::fromUtf8(QJsonDocument(detections).toJson(QJsonDocument::Compact))}
    };

    QString error;
    if (!runPythonSqliteCommand(
            m_resultDbPath,
            QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)),
            &error)) {
        appendQuantLog(QString("<span style='color:#e06c75;'>[数据库] 推理结果保存失败：%1</span>")
                           .arg(error.toHtmlEscaped()));
        return;
    }

    appendQuantLog("<span style='color:#56b6c2;'>[数据库] 推理结果已保存到 app_results.sqlite</span>");
}

void MainWindow::appendLog(const QString &html)
{
    ui->textEdit_log->append(html);
    ui->textEdit_log->verticalScrollBar()->setValue(
        ui->textEdit_log->verticalScrollBar()->maximum());
}

void MainWindow::resetTrainingMetricsChart()
{
    m_clsLossHistory.clear();
    m_mapHistory.clear();
    updateTrainingMetricsChart();
}

void MainWindow::updateTrainingMetricsChart()
{
    if (!ui->label_metrics_chart) {
        return;
    }

    const int width = qMax(ui->label_metrics_chart->width(), 520);
    const int height = qMax(ui->label_metrics_chart->height(), 220);
    QPixmap canvas(width, height);
    canvas.fill(QColor("#1f232a"));

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRect chartRect(52, 24, width - 76, height - 58);
    painter.setPen(QPen(QColor("#3a404a"), 1));
    for (int i = 0; i <= 4; ++i) {
        const int y = chartRect.top() + (chartRect.height() * i) / 4;
        painter.drawLine(chartRect.left(), y, chartRect.right(), y);
    }
    painter.drawRect(chartRect);

    painter.setPen(QColor("#d7dae0"));
    painter.drawText(16, 18, "1.0");
    painter.drawText(16, chartRect.center().y() + 5, "0.5");
    painter.drawText(16, chartRect.bottom() + 5, "0.0");

    painter.setPen(QColor("#e5c07b"));
    painter.drawLine(18, height - 24, 42, height - 24);
    painter.drawText(48, height - 18, "cls_loss");

    painter.setPen(QColor("#61afef"));
    painter.drawLine(150, height - 24, 174, height - 24);
    painter.drawText(180, height - 18, "mAP50");

    painter.setPen(QColor("#8b949e"));
    if (m_clsLossHistory.isEmpty() && m_mapHistory.isEmpty()) {
        painter.drawText(chartRect, Qt::AlignCenter,
                         "No training metrics yet.\nStart training to visualize cls_loss and mAP50.");
        ui->label_metrics_chart->setPixmap(canvas);
        return;
    }

    double maxLoss = 0.0;
    for (double value : m_clsLossHistory) {
        if (qIsFinite(value)) {
            maxLoss = qMax(maxLoss, value);
        }
    }
    if (maxLoss <= 0.0) {
        maxLoss = 1.0;
    }

    auto drawSeries = [&](const QVector<double> &values, const QColor &color, double maxValue) {
        if (values.isEmpty() || maxValue <= 0.0) {
            return;
        }

        QPainterPath path;
        bool started = false;
        const int count = values.size();
        for (int i = 0; i < count; ++i) {
            const double raw = values[i];
            if (!qIsFinite(raw)) {
                continue;
            }
            const double normalized = qBound(0.0, raw / maxValue, 1.0);
            const qreal x = chartRect.left() + (count == 1
                                                ? chartRect.width() / 2.0
                                                : (chartRect.width() * i) / qreal(count - 1));
            const qreal y = chartRect.bottom() - normalized * chartRect.height();
            if (!started) {
                path.moveTo(x, y);
                started = true;
            } else {
                path.lineTo(x, y);
            }
            painter.setBrush(color);
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(QPointF(x, y), 3.2, 3.2);
        }

        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(color, 2));
        painter.drawPath(path);
    };

    drawSeries(m_clsLossHistory, QColor("#e5c07b"), maxLoss);
    drawSeries(m_mapHistory, QColor("#61afef"), 1.0);

    painter.setPen(QColor("#d7dae0"));
    painter.drawText(chartRect.left(), chartRect.bottom() + 22,
                     QString("epoch: %1").arg(qMax(m_clsLossHistory.size(), m_mapHistory.size())));
    if (!m_clsLossHistory.isEmpty()) {
        painter.drawText(chartRect.right() - 190, 18,
                         QString("cls_loss: %1").arg(m_clsLossHistory.last(), 0, 'f', 4));
    }
    if (!m_mapHistory.isEmpty()) {
        painter.drawText(chartRect.right() - 190, 36,
                         QString("mAP50: %1").arg(m_mapHistory.last(), 0, 'f', 4));
    }

    ui->label_metrics_chart->setPixmap(canvas);
}

void MainWindow::setTrainingState(bool training)
{
    m_isTraining = training;
    ui->pushButton_start->setEnabled(!training);
    ui->pushButton_stop->setEnabled(training);
    ui->action_start_train->setEnabled(!training);
    ui->action_stop_train->setEnabled(training);
    ui->groupBox_dataset->setEnabled(!training);
    ui->groupBox_params->setEnabled(!training);

    if (training) {
        ui->label_status->setText("训练中");
        ui->label_status->setStyleSheet("QLabel{color:#e5c07b;font-size:13px;font-weight:bold;background:transparent;border:none;}");
    } else {
        ui->label_status->setText("就绪");
        ui->label_status->setStyleSheet("QLabel{color:#2ecc71;font-size:13px;font-weight:bold;background:transparent;border:none;}");
    }
}

void MainWindow::parseOutputLine(const QString &line)
{
    if (line.startsWith("PROGRESS:")) {
        int val = line.mid(9).toInt();
        val = qBound(0, val, 100);
        ui->progressBar->setValue(val);
        ui->label_progress_pct->setText(QString("%1%").arg(val));
        return;
    }
    if (line.startsWith("EPOCH_PROGRESS:")) {
        int val = line.mid(15).toInt();
        val = qBound(0, val, 100);
        ui->progressBar_epoch->setValue(val);
        ui->label_epoch_pct->setText(QString("%1%").arg(val));
        return;
    }
    if (line.startsWith("EPOCH:")) {
        QStringList parts = line.mid(6).split("/");
        if (parts.size() == 2) {
            m_currentEpoch = parts[0].toInt();
            m_totalEpochs  = parts[1].toInt();
            ui->label_epoch_info->setText(QString("Epoch：%1 / %2").arg(m_currentEpoch).arg(m_totalEpochs));
            if (m_totalEpochs > 0) {
                int pct = (m_currentEpoch * 100) / m_totalEpochs;
                ui->progressBar->setValue(pct);
                ui->label_progress_pct->setText(QString("%1%").arg(pct));
            }
        }
        return;
    }
    if (line.startsWith("LOSSES:")) {
        const QStringList parts = line.mid(7).split(":");
        if (parts.size() >= 2) {
            m_clsLossHistory.append(parts[1].toDouble());
            updateTrainingMetricsChart();
            ui->label_loss_info->setText(QString("cls_loss：%1").arg(parts[1]));
        }
        return;
    }
    if (line.startsWith("METRICS:")) {
        const QStringList parts = line.mid(8).split(":");
        if (parts.size() >= 2) {
            m_lastMap50 = parts[0].toDouble();
            m_lastMap50_95 = parts[1].toDouble();
            m_mapHistory.append(m_lastMap50);
            updateTrainingMetricsChart();
            ui->label_map_info->setText(
                QString("mAP：%1 / %2").arg(parts[0], parts[1]));
        }
        return;
    }
    if (line.startsWith("MAP:")) {
        m_lastMap50 = line.mid(4).toDouble();
        m_mapHistory.append(m_lastMap50);
        updateTrainingMetricsChart();
        ui->label_map_info->setText("mAP：" + line.mid(4));
        return;
    }
    if (line.startsWith("BEST_MODEL:")) {
        m_lastBestModelPath = line.mid(11).trimmed();
        appendLog(QString("<span style='color:#98c379;'>[模型] 最佳权重：%1</span>")
                      .arg(m_lastBestModelPath.toHtmlEscaped()));
        return;
    }
    if (line.contains("TRAIN_DONE")) {
        m_timer->stop();
        ui->progressBar->setValue(100);
        ui->progressBar_epoch->setValue(100);
        ui->label_progress_pct->setText("100%");
        ui->label_epoch_pct->setText("100%");
        setTrainingState(false);
        appendLog("<br><span style='color:#98c379;font-weight:bold;font-size:14px;'>"
                  "[OK] 训练任务已成功完成！</span>");
        appendLog(QString("<span style='color:#5c6370;'>总用时：%1</span>").arg(formatElapsed()));
        if (!m_lastBestModelPath.isEmpty()) {
            appendLog(QString("<span style='color:#98c379;'>最佳模型：%1</span>")
                          .arg(m_lastBestModelPath.toHtmlEscaped()));
        }
        saveTrainingResult();
        statusBar()->showMessage("训练完成！总用时：" + formatElapsed());
        QMessageBox::information(this, "训练完成",
            QString("模型训练已成功完成！\n\n总用时：%1").arg(formatElapsed()));
        return;
    }
    if (line.startsWith("TRAIN_ERROR:")) {
        m_timer->stop();
        setTrainingState(false);
        appendLog(QString("<span style='color:#e06c75;font-weight:bold;'>[错误] %1</span>").arg(line.mid(12)));
        statusBar()->showMessage("训练出错");
        return;
    }

    // 日志着色
    if (line.contains(QRegularExpression("(error|ERR|错误|fail|failed|exception)",
                                          QRegularExpression::CaseInsensitiveOption))) {
        appendLog(QString("<span style='color:#e06c75;'>%1</span>").arg(line.toHtmlEscaped()));
    } else if (line.contains(QRegularExpression("(warn|警告)", QRegularExpression::CaseInsensitiveOption))) {
        appendLog(QString("<span style='color:#e5c07b;'>%1</span>").arg(line.toHtmlEscaped()));
    } else if (line.contains(QRegularExpression("epoch", QRegularExpression::CaseInsensitiveOption))) {
        appendLog(QString("<span style='color:#56b6c2;'>%1</span>").arg(line.toHtmlEscaped()));
    } else {
        appendLog(QString("<span style='color:#abb2bf;'>%1</span>").arg(line.toHtmlEscaped()));
    }
}

void MainWindow::updateDatasetInfo()
{
    auto summarizeDir = [](const QString &dir) -> QString {
        if (dir.trimmed().isEmpty()) return "未设置";
        QDir d(dir);
        if (!d.exists()) return "路径不存在";

        QStringList imgFilters = {"*.jpg","*.jpeg","*.png","*.bmp","*.tif","*.tiff"};
        int imgCount = 0;
        {
            QDirIterator it(dir, imgFilters, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) { it.next(); ++imgCount; }
        }
        QStringList annFilters = {"*.txt","*.xml","*.json"};
        int annCount = 0;
        {
            QDirIterator it(dir, annFilters, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) { it.next(); ++annCount; }
        }
        return QString("%1 张图片，%2 个标注文件").arg(imgCount).arg(annCount);
    };

    const QString trainPath = ui->lineEdit_path->text().trimmed();
    const QString valPath = ui->lineEdit_val_path->text().trimmed();
    if (trainPath.isEmpty()) {
        ui->label_dataset_info->setText("尚未选择训练集");
        ui->label_dataset_info->setStyleSheet(
            "QLabel{font-size:11px;color:#e74c3c;padding:3px 6px;background:#fdf2f0;border-radius:3px;border:1px solid #e74c3c;}");
        return;
    }

    const QString trainSummary = summarizeDir(trainPath);
    const QString valSummary = valPath.isEmpty()
        ? "未单独指定（训练时默认复用训练集）"
        : summarizeDir(valPath);

    ui->label_dataset_info->setText(
        QString("训练集：%1\n验证集：%2").arg(trainSummary, valSummary));
    ui->label_dataset_info->setStyleSheet(
        "QLabel{font-size:11px;color:#155724;padding:3px 6px;background:#d4edda;border-radius:3px;border:1px solid #c3e6cb;}");
}

void MainWindow::selectDatasetDir(const QString &dir, bool isValidation)
{
    if (isValidation) {
        ui->lineEdit_val_path->setText(QDir::toNativeSeparators(dir));
        statusBar()->showMessage("已选择验证集：" + dir);
        appendLog(QString("<span style='color:#98c379;'>[数据集] 验证集：%1</span>").arg(dir));
    } else {
        ui->lineEdit_path->setText(QDir::toNativeSeparators(dir));
        statusBar()->showMessage("已选择训练集：" + dir);
        appendLog(QString("<span style='color:#98c379;'>[数据集] 训练集：%1</span>").arg(dir));
    }
    updateDatasetInfo();
}

QString MainWindow::formatElapsed() const
{
    if (!m_elapsedTimer.isValid()) return "00:00:00";
    qint64 ms = m_elapsedTimer.elapsed();
    int h = int(ms / 3600000);
    int m = int((ms % 3600000) / 60000);
    int s = int((ms % 60000) / 1000);
    return QString("%1:%2:%3").arg(h,2,10,QChar('0')).arg(m,2,10,QChar('0')).arg(s,2,10,QChar('0'));
}

// ============================================================
//  量化推理槽函数
// ============================================================

QString MainWindow::getDefaultQuantOutputPath() const
{
    QString modelPath = ui->lineEdit_quant_model->text().trimmed();
    if (modelPath.isEmpty()) return "";
    QFileInfo fi(modelPath);
    QString baseName = fi.baseName();
    QString quantType = ui->comboBox_quant_type->currentText().split(" ").first().toLower();
    return fi.dir().filePath(baseName + "_" + quantType + ".onnx");
}

void MainWindow::on_pushButton_quant_browse_model_clicked()
{
    QString file = QFileDialog::getOpenFileName(
        this, "选择原始模型文件",
        ui->lineEdit_quant_model->text(),
        "模型文件 (*.pt *.onnx *.ptl);;所有文件 (*.*)");
    if (!file.isEmpty()) {
        ui->lineEdit_quant_model->setText(QDir::toNativeSeparators(file));
        // 自动设置默认输出路径
        ui->lineEdit_quant_output->setText(QDir::toNativeSeparators(getDefaultQuantOutputPath()));
        statusBar()->showMessage("已选择模型：" + QFileInfo(file).fileName(), 3000);
    }
}

void MainWindow::on_pushButton_quant_browse_out_clicked()
{
    QString file = QFileDialog::getSaveFileName(
        this, "设置量化后模型输出路径",
        ui->lineEdit_quant_output->text(),
        "ONNX 模型 (*.onnx);;所有文件 (*.*)");
    if (!file.isEmpty()) {
        ui->lineEdit_quant_output->setText(QDir::toNativeSeparators(file));
    }
}

void MainWindow::on_pushButton_quant_calib_browse_clicked()
{
    QString dir = QFileDialog::getExistingDirectory(
        this, "选择校准数据集文件夹",
        ui->lineEdit_quant_calib->text());
    if (!dir.isEmpty()) {
        ui->lineEdit_quant_calib->setText(QDir::toNativeSeparators(dir));
    }
}

void MainWindow::on_pushButton_quant_start_clicked()
{
    QString modelPath = ui->lineEdit_quant_model->text().trimmed();
    if (modelPath.isEmpty()) {
        QMessageBox::warning(this, "缺少模型", "请先选择原始模型文件！");
        return;
    }
    if (!QFile::exists(modelPath)) {
        QMessageBox::warning(this, "模型不存在", "模型文件不存在：\n" + modelPath);
        return;
    }

    QString outputPath = ui->lineEdit_quant_output->text().trimmed();
    if (outputPath.isEmpty()) {
        outputPath = getDefaultQuantOutputPath();
        ui->lineEdit_quant_output->setText(QDir::toNativeSeparators(outputPath));
    }

    setQuantState(true);
    ui->textEdit_quant_log->clear();
    ui->progressBar_quant->setValue(0);
    ui->label_quant_progress_pct->setText("0%");

    appendQuantLog("<span style='color:#e5c07b;'>[系统] 开始量化任务...</span>");
    appendQuantLog(QString("<span style='color:#98c379;'>  模型：%1</span>").arg(modelPath));
    appendQuantLog(QString("<span style='color:#98c379;'>  输出：%1</span>").arg(outputPath));
    appendQuantLog(QString("<span style='color:#98c379;'>  类型：%1</span>").arg(ui->comboBox_quant_type->currentText()));
    appendQuantLog("<span style='color:#5c6370;'>──────────────────────────────────────</span>");

    m_quantTimer.start();

    // 构建参数
    QString quantScript = bundledScriptPath("quantize.py");
    if (quantScript.isEmpty()) {
        setQuantState(false);
        QMessageBox::critical(this, "Missing script", "quantize.py was not found next to the application.");
        return;
    }

    QStringList args;
    args << quantScript
         << "--model_path"  << modelPath
         << "--output_path" << outputPath;

    // 量化类型映射
    QString quantTypeStr;
    int quantIdx = ui->comboBox_quant_type->currentIndex();
    if (quantIdx == 0) quantTypeStr = "int8";
    else if (quantIdx == 1) quantTypeStr = "fp16";
    else quantTypeStr = "dynamic";
    args << "--quant_type" << quantTypeStr;

    QString calibPath = ui->lineEdit_quant_calib->text().trimmed();
    if (!calibPath.isEmpty()) {
        args << "--calib_path" << calibPath;
    }

    args << "--calib_size"   << QString::number(ui->spinBox_quant_calib_size->value())
         << "--calib_batch" << QString::number(ui->spinBox_quant_calib_batch->value())
         << "--img_size"    << ui->comboBox_quant_imgsize->currentText()
         << "--device"      << (ui->comboBox_quant_device->currentIndex() == 0 ? "cpu" : "cuda");

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUTF8", "1");
    m_quantProcess->setProcessEnvironment(env);
    m_quantProcess->start("python", args);

    if (!m_quantProcess->waitForStarted(5000)) {
        setQuantState(false);
        appendQuantLog("<span style='color:#e06c75;'>[错误] 无法启动 Python 解释器！</span>");
        QMessageBox::critical(this, "启动失败", "无法启动 Python 解释器。\n请确认 Python 已安装并加入 PATH。");
    } else {
        statusBar()->showMessage("量化进行中...");
    }
}

void MainWindow::on_pushButton_quant_stop_clicked()
{
    if (m_quantProcess->state() == QProcess::NotRunning) return;
    int ret = QMessageBox::question(this, "确认停止", "确定要停止当前量化任务吗？",
                                   QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (ret != QMessageBox::Yes) return;
    m_quantProcess->kill();
    appendQuantLog("<span style='color:#e06c75;'>[系统] 用户手动停止了量化。</span>");
    setQuantState(false);
}

void MainWindow::onQuantProcessReadyRead()
{
    QByteArray raw = m_quantProcess->readAllStandardOutput();
    QString output = QString::fromUtf8(raw);
    QStringList lines = output.split(QRegularExpression("[\r\n]+"), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        parseQuantOutputLine(trimmed);
    }
}

void MainWindow::onQuantProcessFinished(int exitCode, QProcess::ExitStatus status)
{
    setQuantState(false);
    ui->label_quant_time->setText("用时：" + formatElapsed());

    if (status == QProcess::CrashExit) {
        appendQuantLog("<br><span style='color:#e06c75;font-weight:bold;'>[系统] 量化进程异常崩溃！</span>");
    } else if (exitCode != 0) {
        appendQuantLog(QString("<br><span style='color:#e06c75;font-weight:bold;'>[系统] 量化脚本以错误码 %1 退出。</span>").arg(exitCode));
    }
}

void MainWindow::onQuantProcessError(QProcess::ProcessError error)
{
    Q_UNUSED(error)
    setQuantState(false);
    appendQuantLog(QString("<span style='color:#e06c75;'>[进程错误] %1</span>").arg(m_quantProcess->errorString()));
}

void MainWindow::parseQuantOutputLine(const QString &line)
{
    if (line.startsWith("Q_PROGRESS:")) {
        int val = line.mid(11).toInt();
        val = qBound(0, val, 100);
        ui->progressBar_quant->setValue(val);
        ui->label_quant_progress_pct->setText(QString("%1%").arg(val));
        return;
    }
    if (line.startsWith("Q_STATUS:")) {
        ui->label_quant_status->setText("状态：" + line.mid(9));
        appendQuantLog(QString("<span style='color:#56b6c2;'>[状态] %1</span>").arg(line.mid(9)));
        return;
    }
    if (line.startsWith("Q_LOG:")) {
        appendQuantLog(QString("<span style='color:#abb2bf;'>%1</span>").arg(line.mid(6).toHtmlEscaped()));
        return;
    }
    if (line.startsWith("Q_ERROR:")) {
        appendQuantLog(QString("<span style='color:#e06c75;font-weight:bold;'>[错误] %1</span>").arg(line.mid(8).toHtmlEscaped()));
        return;
    }
    if (line.startsWith("Q_DONE:")) {
        QString outputPath = line.mid(7);
        appendQuantLog("<br><span style='color:#98c379;font-weight:bold;font-size:14px;'>"
                       "[OK] 量化任务已完成！</span>");
        appendQuantLog(QString("<span style='color:#98c379;'>量化后模型：%1</span>").arg(outputPath));
        setQuantState(false);
        statusBar()->showMessage("量化完成！");
        QMessageBox::information(this, "量化完成",
            QString("模型量化已完成！\n\n输出路径：%1\n\n可使用此模型进行推理。").arg(outputPath));
        // 自动填入推理模型路径
        QFileInfo quantFileInfo(outputPath);
        QString preferredInferModel = quantFileInfo.dir().filePath("best.onnx");
        if (!QFileInfo::exists(preferredInferModel)) {
            preferredInferModel = outputPath;
        }
        ui->lineEdit_infer_model->setText(QDir::toNativeSeparators(preferredInferModel));
        return;
    }
    // 普通日志
    appendQuantLog(QString("<span style='color:#abb2bf;'>%1</span>").arg(line.toHtmlEscaped()));
}

// ── 推理相关槽函数 ────────────────────────────────────────

void MainWindow::on_pushButton_infer_browse_model_clicked()
{
    QString file = QFileDialog::getOpenFileName(
        this, "选择推理模型",
        ui->lineEdit_infer_model->text(),
        "模型文件 (*.pt *.onnx *.int8.onnx *.fp16.onnx);;所有文件 (*.*)");
    if (!file.isEmpty()) {
        ui->lineEdit_infer_model->setText(QDir::toNativeSeparators(file));
    }
}

void MainWindow::on_pushButton_infer_browse_img_clicked()
{
    QString file = QFileDialog::getOpenFileName(
        this, "选择待推理图片",
        "",
        "图片文件 (*.jpg *.jpeg *.png *.bmp *.tif *.tiff);;所有文件 (*.*)");
    if (!file.isEmpty()) {
        ui->lineEdit_infer_img->setText(QDir::toNativeSeparators(file));
        // 显示原图
        QPixmap pix(file);
        if (!pix.isNull()) {
            ui->label_infer_result_img->setPixmap(pix.scaled(
                ui->label_infer_result_img->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }
}

void MainWindow::on_pushButton_infer_run_clicked()
{
    QString modelPath = ui->lineEdit_infer_model->text().trimmed();
    if (modelPath.isEmpty()) {
        QMessageBox::warning(this, "缺少模型", "请先选择推理模型！");
        return;
    }
    if (!QFile::exists(modelPath)) {
        QMessageBox::warning(this, "模型不存在", "模型文件不存在：\n" + modelPath);
        return;
    }

    QString imgPath = ui->lineEdit_infer_img->text().trimmed();
    if (imgPath.isEmpty()) {
        QMessageBox::warning(this, "缺少图片", "请先选择待推理图片！");
        return;
    }
    if (!QFile::exists(imgPath)) {
        QMessageBox::warning(this, "图片不存在", "图片文件不存在：\n" + imgPath);
        return;
    }

    setInferState(true);
    ui->label_infer_det_count->setText("Result: -");
    ui->label_infer_time->setText("Time: - ms");
    ui->label_infer_result_img->setText("Running inference...");
    ui->listWidget_infer_results->clear();
    ui->label_infer_det_count->setText("检测数量: -");
    ui->label_infer_time->setText("耗时: - ms");
    ui->label_infer_result_img->setText("推理中...");

    appendQuantLog("<span style='color:#e5c07b;'>[推理] 开始推理...</span>");
    appendQuantLog(QString("<span style='color:#98c379;'>  模型：%1</span>").arg(modelPath));
    appendQuantLog(QString("<span style='color:#98c379;'>  图片：%1</span>").arg(QFileInfo(imgPath).fileName()));

    QString inferScript = bundledScriptPath("infer.py");
    if (inferScript.isEmpty()) {
        setInferState(false);
        QMessageBox::critical(this, "Missing script", "infer.py was not found next to the application.");
        return;
    }

    // 输出图片路径（在临时目录生成结果图片）
    QFileInfo fi(imgPath);
    QString resultImgPath = QDir::temp().filePath("infer_result_" + fi.fileName());

    QStringList args;
    args << inferScript
         << "--model_path"   << modelPath
         << "--image_path"   << imgPath
         << "--img_size"     << ui->comboBox_quant_imgsize->currentText()
         << "--conf_thres"   << QString::number(ui->doubleSpinBox_infer_conf->value())
         << "--iou_thres"    << QString::number(ui->doubleSpinBox_infer_iou->value())
         << "--device"       << (ui->comboBox_quant_device->currentIndex() == 0 ? "cpu" : "cuda")
         << "--result_json"  << QDir::temp().filePath("infer_result.json")
         << "--output_image" << resultImgPath;

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUTF8", "1");
    m_inferProcess->setProcessEnvironment(env);
    m_inferProcess->start("python", args);

    if (!m_inferProcess->waitForStarted(5000)) {
        setInferState(false);
        appendQuantLog("<span style='color:#e06c75;'>[推理错误] 无法启动 Python 解释器！</span>");
        QMessageBox::critical(this, "启动失败", "无法启动 Python 解释器。");
    } else {
        statusBar()->showMessage("推理进行中...");
    }
}

void MainWindow::onInferProcessReadyRead()
{
    QByteArray raw = m_inferProcess->readAllStandardOutput();
    QString output = QString::fromUtf8(raw);
    QStringList lines = output.split(QRegularExpression("[\r\n]+"), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        // JSON 结果行（以 { 开头）
        if (trimmed.startsWith("{")) {
            parseInferResult(trimmed);
        } else {
            // 普通日志输出到 stderr，显示在日志区
            appendQuantLog(QString("<span style='color:#5c6370;'>%1</span>").arg(trimmed.toHtmlEscaped()));
        }
    }
}

void MainWindow::onInferProcessFinished(int exitCode, QProcess::ExitStatus status)
{
    setInferState(false);
    if (status == QProcess::CrashExit) {
        appendQuantLog("<span style='color:#e06c75;'>[推理错误] 推理进程崩溃！</span>");
    } else if (exitCode != 0) {
        appendQuantLog(QString("<span style='color:#e06c75;'>[推理错误] 推理脚本以错误码 %1 退出。</span>").arg(exitCode));
    }
    statusBar()->showMessage("推理完成");
}

void MainWindow::parseInferResult(const QString &jsonStr)
{
    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        appendQuantLog(QString("<span style='color:#e06c75;'>[JSON解析错误] %1</span>").arg(parseError.errorString()));
        return;
    }

    QJsonObject root = doc.object();
    if (root.contains("prediction") && root.value("success").toBool()) {
        const QJsonObject prediction = root.value("prediction").toObject();
        const QJsonArray topk = root.value("topk").toArray();
        const double inferenceTime = root.value("inference_time_ms").toDouble();
        const QString imgPath = root.value("image_path").toString();
        const QString className = prediction.value("class_name").toString();
        const double conf = prediction.value("confidence").toDouble();

        ui->label_infer_det_count->setText(
            QString("Result: %1 (%2%)")
                .arg(className, QString::number(conf * 100.0, 'f', 1)));
        ui->label_infer_time->setText(QString("Time: %1 ms").arg(inferenceTime, 0, 'f', 1));
        ui->listWidget_infer_results->clear();

        for (int i = 0; i < topk.size(); ++i) {
            const QJsonObject item = topk[i].toObject();
            ui->listWidget_infer_results->addItem(
                QString("#%1 %2 (%3%)")
                    .arg(i + 1)
                    .arg(item.value("class_name").toString())
                    .arg(QString::number(item.value("confidence").toDouble() * 100.0, 'f', 1)));
        }

        QFileInfo fi(imgPath);
        const QString resultImgPath = QDir::temp().filePath("infer_result_" + fi.fileName());
        QPixmap pix(QFile::exists(resultImgPath) ? resultImgPath : imgPath);
        if (!pix.isNull()) {
            ui->label_infer_result_img->setPixmap(pix.scaled(
                ui->scrollArea_infer_result->size().boundedTo(QSize(1200, 900)),
                Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }

        appendQuantLog(QString("<span style='color:#98c379;'>[Inference] %1 (%2%) in %3 ms</span>")
            .arg(className)
            .arg(QString::number(conf * 100.0, 'f', 1))
            .arg(QString::number(inferenceTime, 'f', 1)));
        saveInferenceResult(root);
        return;
    }
    if (!root.value("success").toBool()) {
        QString error = root.value("error").toString();
        appendQuantLog(QString("<span style='color:#e06c75;'>[推理失败] %1</span>").arg(error));
        ui->label_infer_result_img->setText("推理失败: " + error);
        return;
    }

    // 解析检测结果
    QJsonArray detections = root.value("detections").toArray();
    double inferenceTime = root.value("inference_time_ms").toDouble();
    int imgW = root.value("image_w").toInt();
    int imgH = root.value("image_h").toInt();
    QString imgPath = root.value("image_path").toString();

    // 更新统计信息
    ui->label_infer_det_count->setText(QString("检测数量: %1").arg(detections.size()));
    ui->label_infer_time->setText(QString("耗时: %1 ms").arg(inferenceTime, 0, 'f', 1));

    // 更新检测列表
    ui->listWidget_infer_results->clear();
    for (int i = 0; i < detections.size(); ++i) {
        QJsonObject det = detections[i].toObject();
        QString className = det.value("class_name").toString();
        double conf = det.value("confidence").toDouble();
        QJsonArray bbox = det.value("bbox").toArray();
        QString itemText = QString("#%1 %2 (%3%) [%4,%5 %6x%7]")
            .arg(i + 1)
            .arg(className)
            .arg(QString::number(conf * 100.0, 'f', 1))
            .arg(int(bbox[0].toDouble()))
            .arg(int(bbox[1].toDouble()))
            .arg(int(bbox[2].toDouble()))
            .arg(int(bbox[3].toDouble()));
        ui->listWidget_infer_results->addItem(itemText);
    }

    // 尝试加载 Python 脚本生成的结果图片
    QFileInfo fi(imgPath);
    QString resultImgPath = QDir::temp().filePath("infer_result_" + fi.fileName());
    if (QFile::exists(resultImgPath)) {
        QPixmap pix(resultImgPath);
        if (!pix.isNull()) {
            ui->label_infer_result_img->setPixmap(pix.scaled(
                ui->scrollArea_infer_result->size().boundedTo(QSize(1200, 900)),
                Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else {
            // 回退：自己绘制
            drawInferResultImage(imgPath, detections);
        }
    } else {
        // 使用 C++ 绘制
        drawInferResultImage(imgPath, detections);
    }

    appendQuantLog(QString("<span style='color:#98c379;'>[推理完成] 检测到 %1 个目标，耗时 %2 ms</span>")
        .arg(detections.size()).arg(inferenceTime, 0, 'f', 1));
    saveInferenceResult(root);
}

void MainWindow::drawInferResultImage(const QString &imgPath, const QJsonArray &detections)
{
    QImage image(imgPath);
    if (image.isNull()) {
        ui->label_infer_result_img->setText("无法加载图片");
        return;
    }

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);

    static const QVector<QColor> colors = {
        Qt::red, Qt::green, Qt::blue, Qt::yellow,
        Qt::cyan, Qt::magenta, Qt::darkRed, Qt::darkGreen,
        Qt::darkBlue, Qt::darkYellow, Qt::darkCyan, Qt::darkMagenta
    };

    for (int i = 0; i < detections.size(); ++i) {
        QJsonObject det = detections[i].toObject();
        QJsonArray bbox = det.value("bbox").toArray();
        double conf = det.value("confidence").toDouble();
        QString className = det.value("class_name").toString();

        int x = int(bbox[0].toDouble());
        int y = int(bbox[1].toDouble());
        int w = int(bbox[2].toDouble());
        int h = int(bbox[3].toDouble());

        QColor color = colors[i % colors.size()];
        QPen pen(color);
        pen.setWidth(2);
        painter.setPen(pen);
        painter.drawRect(x, y, w, h);

        // 绘制标签背景
        QString label = QString("%1 %.1f%%").arg(className).arg(conf * 100);
        QFont font = painter.font();
        font.setPointSize(10);
        painter.setFont(font);

        QRectF labelRect(x, y - 18, painter.fontMetrics().horizontalAdvance(label) + 6, 16);
        painter.fillRect(labelRect, color);
        painter.setPen(Qt::white);
        painter.drawText(labelRect, Qt::AlignCenter, label);
        painter.setPen(pen);
    }

    // 显示结果图片
    ui->label_infer_result_img->setPixmap(QPixmap::fromImage(image).scaled(
        ui->scrollArea_infer_result->size().boundedTo(QSize(1200, 900)),
        Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void MainWindow::appendQuantLog(const QString &html)
{
    ui->textEdit_quant_log->append(html);
    ui->textEdit_quant_log->verticalScrollBar()->setValue(
        ui->textEdit_quant_log->verticalScrollBar()->maximum());
}

void MainWindow::setQuantState(bool quantizing)
{
    m_isQuantizing = quantizing;
    ui->pushButton_quant_start->setEnabled(!quantizing);
    ui->pushButton_quant_stop->setEnabled(quantizing);
    ui->groupBox_quant_model->setEnabled(!quantizing);
    ui->groupBox_quant_params->setEnabled(!quantizing);
    ui->groupBox_quant_control->setEnabled(true);  // 始终可用

    if (quantizing) {
        ui->label_quant_status->setText("状态：量化中");
        ui->label_quant_status->setStyleSheet("QLabel{color:#e5c07b;font-weight:bold;}");
    } else {
        ui->label_quant_status->setText("状态：就绪");
        ui->label_quant_status->setStyleSheet("QLabel{color:#2ecc71;font-weight:bold;}");
    }
}

void MainWindow::setInferState(bool inferring)
{
    m_isInferring = inferring;
    ui->pushButton_infer_run->setEnabled(!inferring);
    ui->groupBox_infer_config->setEnabled(!inferring);
}
