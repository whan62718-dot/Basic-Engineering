#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QProcess>
#include <QTimer>
#include <QElapsedTimer>
#include <QDateTime>
#include <QMap>
#include <QVector>

#include "annotation.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private slots:
    // ===== 训练相关槽 =====
    void on_pushButton_select_clicked();
    void on_pushButton_select_val_clicked();
    void on_pushButton_script_clicked();
    void on_pushButton_start_clicked();
    void on_pushButton_stop_clicked();
    void on_pushButton_clear_log_clicked();
    void on_pushButton_save_log_clicked();
    void on_action_open_dataset_triggered();
    void on_action_save_log_triggered();
    void on_action_exit_triggered();
    void on_action_start_train_triggered();
    void on_action_stop_train_triggered();
    void on_action_about_triggered();
    void onProcessReadyRead();
    void onProcessFinished(int exitCode, QProcess::ExitStatus status);
    void onProcessError(QProcess::ProcessError error);
    void onTimerTick();

    // ===== 标注相关槽 =====
    void on_action_open_ann_folder_triggered();
    void on_pushButton_ann_open_clicked();
    void on_pushButton_ann_prev_clicked();
    void on_pushButton_ann_next_clicked();
    void on_pushButton_ann_zoom_in_clicked();
    void on_pushButton_ann_zoom_out_clicked();
    void on_pushButton_ann_fit_clicked();
    void on_pushButton_ann_add_class_clicked();
    void on_pushButton_ann_del_class_clicked();
    void on_pushButton_ann_del_box_clicked();
    void on_pushButton_ann_undo_clicked();
    void on_pushButton_ann_save_clicked();
    void on_pushButton_ann_save_all_clicked();
    void on_listWidget_images_currentRowChanged(int row);
    void on_listWidget_classes_currentRowChanged(int row);
    void on_comboBox_ann_class_currentIndexChanged(int index);
    void onAnnotationBoxSelected(const BBoxData &box);
    void onAnnotationBoxCountChanged(int count);
    void onAnnotationMouseMoved(const QString &coords);

    // ===== 量化推理相关槽 =====
    void on_pushButton_quant_browse_model_clicked();
    void on_pushButton_quant_browse_out_clicked();
    void on_pushButton_quant_calib_browse_clicked();
    void on_pushButton_quant_start_clicked();
    void on_pushButton_quant_stop_clicked();
    void on_pushButton_infer_browse_model_clicked();
    void on_pushButton_infer_browse_img_clicked();
    void on_pushButton_infer_run_clicked();
    void onQuantProcessReadyRead();
    void onQuantProcessFinished(int exitCode, QProcess::ExitStatus status);
    void onQuantProcessError(QProcess::ProcessError error);
    void onInferProcessReadyRead();
    void onInferProcessFinished(int exitCode, QProcess::ExitStatus status);

private:
    Ui::MainWindow *ui;

    // 训练
    QProcess     *m_process;
    QTimer       *m_timer;
    QElapsedTimer m_elapsedTimer;
    bool          m_isTraining;
    int           m_currentEpoch;
    int           m_totalEpochs;
    double        m_lastMap50;
    double        m_lastMap50_95;
    QString       m_lastBestModelPath;
    QVector<double> m_clsLossHistory;
    QVector<double> m_mapHistory;

    // 标注
    AnnotationScene *m_annScene;
    QString           m_annFolder;
    QStringList       m_annImageFiles;
    int               m_annCurrentIdx;
    QMap<QString, QList<BBoxData>> m_annCache;  // 路径 -> 标注缓存
    bool              m_syncingAnnClass;

    // 量化
    QProcess     *m_quantProcess;
    QElapsedTimer m_quantTimer;
    bool          m_isQuantizing;
    bool          m_isInferring;

    // 推理
    QProcess     *m_inferProcess;

    // 结果数据库
    QString       m_resultDbPath;

    // 私有工具方法
    void appendLog(const QString &html);
    void setTrainingState(bool training);
    void parseOutputLine(const QString &line);
    void resetTrainingMetricsChart();
    void updateTrainingMetricsChart();
    void updateDatasetInfo();
    QString formatElapsed() const;
    bool validateInputs();
    void selectDatasetDir(const QString &dir, bool isValidation = false);

    // 标注工具
    void loadAnnotationFolder(const QString &dir);
    void loadAnnotationImage(int idx);
    void refreshAnnotationBoxList();
    void addDefaultClasses();

    // 量化推理工具
    void appendQuantLog(const QString &html);
    void setQuantState(bool quantizing);
    void parseQuantOutputLine(const QString &line);
    void setInferState(bool inferring);
    void parseInferResult(const QString &jsonStr);
    void drawInferResultImage(const QString &imgPath, const QJsonArray &detections);
    QString getDefaultQuantOutputPath() const;
    bool initResultDatabase();
    void saveTrainingResult();
    void saveInferenceResult(const QJsonObject &root);
};

#endif // MAINWINDOW_H
