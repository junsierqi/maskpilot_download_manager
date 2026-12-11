#include "download_name.h"
#include "media_origins_widget.h"
#include "media_selection_widget.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <cmath>
#include <maskpilot/domain/kad.h>
#include <maskpilot/ui/add_download_dialog.h>
#include <random>

namespace maskpilot {
namespace {
std::filesystem::path nativePath(const QString& s) { return std::filesystem::path(s.toStdU16String()); }
QString safeName(const QString& url) { return ui::defaultDownloadName(url); }
} // namespace
struct AddDownloadDialog::Impl {
    QLineEdit *url, *destination, *referrer, *agent, *cookie, *authorization, *proxy, *checksum;
    QLineEdit *proxyUsername, *proxyPassword;
    QCheckBox* proxyAuthenticationRequired;
    QCheckBox *originAuthenticationRequired = nullptr, *rememberProxy = nullptr;
    QLabel* storageNotice = nullptr;
    bool storedProxy = false;
    bool chinese = false;
    QString storedProxyEndpoint;
    QComboBox* category;
    QComboBox* queue;
    QSpinBox *connections, *speed, *priority;
    QCheckBox *paused, *schedule, *stop;
    QDateTimeEdit *startTime, *stopTime;
    QPlainTextEdit* headers;
    QPlainTextEdit* mirrorUrls;
    QLineEdit* mirrorBytes;
    QPlainTextEdit *ed2kServers, *ed2kSources, *ed2kKadNodes;
    QComboBox *httpMethod, *postContentType;
    QPlainTextEdit* postBody;
    QCheckBox* postConfirmed;
    QCheckBox* media;
    QCheckBox* live;
    QComboBox* liveFormat;
    QSpinBox *liveDuration, *liveSize;
    QLineEdit *rtspUsername, *rtspPassword;
    std::int64_t exactLiveBytes = 1024LL * 1024 * 1024;
    ui::MediaSelectionWidget* selection;
    ui::MediaOriginsWidget* origins = nullptr;
    std::string mediaTaskId;
    std::int64_t maxStoredBytes = 0;
    bool sameOriginRedirectOnly = false;
    QLineEdit *downloader, *muxer;
    QLineEdit *ftpUsername, *ftpPassword, *ftpCa;
    QCheckBox *ftpTls, *ftpActive;
    QLineEdit *sftpUsername, *sftpPassword, *sftpHostKey, *sftpPrivateKey, *sftpKeyPassphrase;
    QComboBox* sftpAuthentication;
    QCheckBox *torrentAll, *torrentSeed;
    QSpinBox* torrentUpload;
    QPlainTextEdit *torrentTrackers, *torrentSubscriptions;
    QCheckBox* torrentReplace;
    QSpinBox *torrentRefresh, *torrentSeedSeconds;
    QDoubleSpinBox* torrentSeedRatio;
    TorrentMetadata torrentMetadata;
    std::vector<int> torrentSelection;
    std::string torrentSource;
    void updateStorage() {
        if (!rememberProxy)
            return;
        const bool supplied = !proxyUsername->text().isEmpty() || !proxyPassword->text().isEmpty();
        const bool retained = storedProxy && proxy->text().trimmed() == storedProxyEndpoint;
        if (storageNotice)
            storageNotice->setText(
                chinese
                    ? (retained ? QStringLiteral(
                                      "已安全保存代理凭据。留空会保留当前配置；输入新凭据后可选择是否保存。")
                                : QStringLiteral("默认不保存代理凭据，重启后需重新输入。SOCKS5 "
                                                 "由代理解析地址；BT 代理使用 TCP。"))
                    : (retained ? QStringLiteral("Proxy credentials are saved. Leave fields empty to keep "
                                                 "them, or enter replacements and choose whether to save.")
                                : QStringLiteral(
                                      "Saving proxy credentials is optional. Otherwise reenter them after "
                                      "restart. SOCKS5 resolves remotely; proxied BT uses TCP.")));
        if (retained && !supplied) {
            rememberProxy->setChecked(true);
            rememberProxy->setEnabled(false);
        } else {
            rememberProxy->setEnabled(supplied && !proxy->text().trimmed().isEmpty());
            if (!supplied)
                rememberProxy->setChecked(false);
        }
    }
};
AddDownloadDialog::AddDownloadDialog(bool chinese, QWidget* parent, QString initialUrl)
    : QDialog(parent), impl_(std::make_unique<Impl>()) {
    impl_->chinese = chinese;
    auto t = [chinese](const char* en, const char* zh) { return QString::fromUtf8(chinese ? zh : en); };
    setWindowTitle(t("New download", "新建下载"));
    resize(680, 610);
    setMinimumWidth(560);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(16);
    auto* heading = new QLabel(t("Add a download", "添加一个下载任务"));
    heading->setStyleSheet("font-size:21px;font-weight:600;");
    layout->addWidget(heading);
    auto* tabs = new QTabWidget;
    layout->addWidget(tabs);
    auto* basic = new QWidget;
    auto* form = new QFormLayout(basic);
    form->setSpacing(14);
    impl_->url = new QLineEdit;
    impl_->url->setObjectName("downloadUrl");
    impl_->url->setMaxLength(static_cast<int>(maxEd2kLinkBytes));
    impl_->url->setText(initialUrl);
    impl_->url->setPlaceholderText("https://example.com/file.zip / ftp://example.com/file.zip");
    auto* sourceRow = new QWidget;
    auto* sourceLayout = new QHBoxLayout(sourceRow);
    sourceLayout->setContentsMargins(0, 0, 0, 0);
    sourceLayout->addWidget(impl_->url);
    auto* torrentFile = new QPushButton(t("Torrent…", "种子文件…"));
    torrentFile->setObjectName("chooseTorrentFile");
    sourceLayout->addWidget(torrentFile);
    form->addRow(t("Source", "下载来源"), sourceRow);
    QSettings settings;
    const auto folder =
        settings
            .value("downloadDirectory", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation))
            .toString();
    impl_->destination = new QLineEdit(QDir(folder).filePath(safeName(initialUrl)));
    impl_->destination->setObjectName("downloadDestination");
    auto* pathRow = new QWidget;
    auto* pathLayout = new QHBoxLayout(pathRow);
    pathLayout->setContentsMargins(0, 0, 0, 0);
    pathLayout->addWidget(impl_->destination);
    auto* browse = new QPushButton(t("Browse…", "浏览…"));
    pathLayout->addWidget(browse);
    form->addRow(t("Save as", "保存为"), pathRow);
    connect(browse, &QPushButton::clicked, this, [this] {
        const bool torrent = isTorrentUrl(impl_->url->text().toStdString());
        auto path = torrent ? QFileDialog::getExistingDirectory(
                                  this, windowTitle(), QFileInfo(impl_->destination->text()).absolutePath())
                            : QFileDialog::getSaveFileName(this, windowTitle(), impl_->destination->text());
        if (torrent && !path.isEmpty())
            path = QDir(path).filePath(safeName(impl_->url->text()));
        if (!path.isEmpty())
            impl_->destination->setText(path);
    });
    connect(torrentFile, &QPushButton::clicked, this, [this, t] {
        const auto file =
            QFileDialog::getOpenFileName(this, t("Open torrent", "打开种子"), {}, "Torrent (*.torrent)");
        if (file.isEmpty())
            return;
        impl_->url->setText("torrent:" + QDir::fromNativeSeparators(file));
        const auto parent = QFileInfo(impl_->destination->text()).absolutePath();
        impl_->destination->setText(QDir(parent).filePath(safeName(impl_->url->text())));
    });
    connect(impl_->url, &QLineEdit::textEdited, this, [this] {
        if (impl_->origins)
            impl_->origins->invalidateAccess();
        const bool required = requiresOriginAuthentication(specification());
        impl_->cookie->clear();
        impl_->authorization->clear();
        impl_->headers->clear();
        impl_->ftpUsername->clear();
        impl_->ftpPassword->clear();
        impl_->referrer->clear();
        impl_->originAuthenticationRequired->setChecked(required);
        auto path = QFileInfo(impl_->destination->text()).absolutePath();
        impl_->destination->setText(QDir(path).filePath(safeName(impl_->url->text())));
    });
    impl_->category = new QComboBox;
    impl_->queue = new QComboBox;
    impl_->queue->setObjectName("downloadQueue");
    impl_->queue->addItem(t("Default", "默认队列"), defaultQueueId);
    form->addRow(t("Queue", "下载队列"), impl_->queue);
    impl_->category->setEditable(true);
    impl_->category->addItems({"General", "Documents", "Software", "Video", "Music", "Archives"});
    const auto extension = QFileInfo(safeName(initialUrl)).suffix().toLower();
    const auto rules =
        settings
            .value("categoryRules",
                   "Documents=pdf,doc,docx,xls,xlsx,ppt,pptx,txt\nSoftware=exe,msi,msix\nVideo=mp4,mkv,webm,"
                   "mov\nMusic=mp3,flac,wav,m4a\nArchives=zip,7z,rar,tar,gz")
            .toString();
    for (const auto& rule : rules.split('\n', Qt::SkipEmptyParts)) {
        auto equal = rule.indexOf('=');
        if (equal > 0 && rule.mid(equal + 1).toLower().split(',', Qt::SkipEmptyParts).contains(extension))
            impl_->category->setCurrentText(rule.left(equal).trimmed());
    }
    auto applyCategoryFolder = [this, folder] {
        QSettings current;
        if (!current.value("categorySubfolders", false).toBool() || impl_->destination->isModified())
            return;
        auto name = impl_->category->currentText();
        name.replace(QRegularExpression(R"([<>:"/\\|?*\x00-\x1f])"), "_");
        if (name == "." || name == ".." || name.isEmpty())
            name = "General";
        impl_->destination->setText(QDir(QDir(folder).filePath(name)).filePath(safeName(impl_->url->text())));
    };
    connect(impl_->category, &QComboBox::currentTextChanged, this,
            [applyCategoryFolder](const QString&) { applyCategoryFolder(); });
    applyCategoryFolder();
    form->addRow(t("Category", "分类"), impl_->category);
    impl_->connections = new QSpinBox;
    impl_->connections->setRange(1, 8);
    impl_->connections->setValue(settings.value("connections", 4).toInt());
    form->addRow(t("HTTP connections", "HTTP 连接数"), impl_->connections);
    impl_->speed = new QSpinBox;
    impl_->speed->setRange(0, 1000000);
    impl_->speed->setSuffix(" KiB/s");
    impl_->speed->setSpecialValueText(t("Unlimited", "不限速"));
    form->addRow(t("Speed limit", "任务限速"), impl_->speed);
    impl_->paused = new QCheckBox(t("Add paused", "添加后暂停"));
    impl_->paused->setObjectName("addPaused");
    form->addRow(impl_->paused);
    impl_->originAuthenticationRequired =
        new QCheckBox(t("Require source sign-in details before starting", "开始任务前必须提供来源登录信息"));
    impl_->originAuthenticationRequired->setObjectName("originAuthenticationRequired");
    impl_->originAuthenticationRequired->setToolTip(t(
        "Source credentials stay in memory. Clear this only when the resource can be downloaded anonymously.",
        "来源凭据仅在当前会话有效；只有来源允许匿名下载时才取消此要求。"));
    form->addRow(impl_->originAuthenticationRequired);
    tabs->addTab(basic, t("Download", "下载"));
    auto* planning = new QWidget;
    auto* plan = new QFormLayout(planning);
    plan->setSpacing(14);
    impl_->priority = new QSpinBox;
    impl_->priority->setRange(-10, 10);
    plan->addRow(t("Priority", "优先级"), impl_->priority);
    impl_->schedule = new QCheckBox(t("Start at a specific time", "定时开始"));
    plan->addRow(impl_->schedule);
    impl_->startTime = new QDateTimeEdit(QDateTime::currentDateTime().addSecs(3600));
    impl_->startTime->setCalendarPopup(true);
    impl_->startTime->setDisplayFormat("yyyy-MM-dd HH:mm:ss t");
    impl_->startTime->setEnabled(false);
    plan->addRow(t("Start", "开始时间"), impl_->startTime);
    connect(impl_->schedule, &QCheckBox::toggled, impl_->startTime, &QWidget::setEnabled);
    impl_->stop = new QCheckBox(t("Pause at a specific time", "定时暂停"));
    plan->addRow(impl_->stop);
    impl_->stopTime = new QDateTimeEdit(QDateTime::currentDateTime().addSecs(7200));
    impl_->stopTime->setCalendarPopup(true);
    impl_->stopTime->setDisplayFormat("yyyy-MM-dd HH:mm:ss t");
    impl_->stopTime->setEnabled(false);
    plan->addRow(t("Stop", "暂停时间"), impl_->stopTime);
    connect(impl_->stop, &QCheckBox::toggled, impl_->stopTime, &QWidget::setEnabled);
    tabs->addTab(planning, t("Queue & schedule", "队列与计划"));
    auto* advanced = new QWidget;
    auto* options = new QFormLayout(advanced);
    options->setSpacing(10);
    auto line = [&](QLineEdit*& field, const QString& label) {
        field = new QLineEdit;
        options->addRow(label, field);
    };
    line(impl_->referrer, t("Referrer", "来源页面"));
    line(impl_->agent, t("User agent", "用户代理"));
    impl_->agent->setText(QString::fromLatin1(defaultUserAgent));
    line(impl_->cookie, "Cookie");
    impl_->cookie->setObjectName("requestCookie");
    impl_->cookie->setEchoMode(QLineEdit::Password);
    line(impl_->authorization, t("Authorization", "认证头"));
    impl_->authorization->setObjectName("requestAuthorization");
    impl_->authorization->setEchoMode(QLineEdit::Password);
    line(impl_->checksum, "SHA-256");
    impl_->checksum->setPlaceholderText(t("Optional expected checksum", "可选：预期文件摘要"));
    impl_->headers = new QPlainTextEdit;
    impl_->headers->setPlaceholderText("X-Header: value");
    impl_->headers->setMaximumHeight(70);
    options->addRow(t("Extra headers", "附加请求头"), impl_->headers);
    tabs->addTab(advanced, t("Advanced", "高级"));
    auto* mirrorTab = new QWidget;
    auto* mirrorLayout = new QVBoxLayout(mirrorTab);
    auto* mirrorForm = new QFormLayout;
    mirrorForm->setFormAlignment(Qt::AlignTop);
    auto* mirrorNotice = new QLabel(
        t("Alternative sources for the same file. "
          "Anonymous HTTP(S) GET only; a SHA-256 on the Advanced tab is required. "
          "With multiple connections, eligible mirrors share file segments. SHA-256 verifies the complete "
          "file before publication; unavailable parallel sources fall back to individual downloads.",
          "同一文件的备用来源。仅支持匿名 HTTP(S) GET；须在“高级”页填写 SHA-256。"
          "多个连接可从符合条件的镜像并行获取分段，完整文件校验通过后才保存。"
          "并行来源不可用时，按顺序尝试单独下载。"));
    mirrorNotice->setWordWrap(true);
    mirrorNotice->setAlignment(Qt::AlignTop);
    mirrorNotice->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    mirrorLayout->addWidget(mirrorNotice);
    impl_->mirrorUrls = new QPlainTextEdit;
    impl_->mirrorUrls->setObjectName("mirrorUrls");
    impl_->mirrorUrls->setPlaceholderText(
        t("Up to 16 alternative URLs, one per line", "最多 16 个备用地址，每行一个"));
    impl_->mirrorUrls->setMaximumHeight(150);
    impl_->mirrorBytes = new QLineEdit;
    impl_->mirrorBytes->setObjectName("mirrorExpectedBytes");
    impl_->mirrorBytes->setPlaceholderText(
        t("Optional exact byte count; leave empty if unknown", "可选：准确字节数；未知时留空"));
    mirrorForm->addRow(t("Alternative mirrors", "备用镜像"), impl_->mirrorUrls);
    mirrorForm->addRow(t("Expected file bytes", "预期文件字节数"), impl_->mirrorBytes);
    mirrorLayout->addLayout(mirrorForm);
    mirrorLayout->addStretch();
    tabs->addTab(mirrorTab, t("Mirrors", "镜像"));
    auto* requestTab = new QWidget;
    auto* requestForm = new QFormLayout(requestTab);
    impl_->httpMethod = new QComboBox;
    impl_->httpMethod->setObjectName("httpMethod");
    impl_->httpMethod->addItems({"GET", "POST"});
    impl_->postContentType = new QComboBox;
    impl_->postContentType->setObjectName("postContentType");
    impl_->postContentType->setEditable(true);
    impl_->postContentType->addItems({"application/x-www-form-urlencoded", "application/json",
                                      "text/plain; charset=utf-8", "application/octet-stream"});
    impl_->postBody = new QPlainTextEdit;
    impl_->postBody->setObjectName("postBody");
    impl_->postBody->setPlaceholderText(
        t("Encoded request body; maximum 1 MiB. Never saved.", "已编码的请求体，最多 1 MiB，不会保存。"));
    impl_->postConfirmed = new QCheckBox(
        t("Confirm one POST submission (an empty body is allowed)", "确认提交一次 POST（允许空请求体）"));
    impl_->postConfirmed->setObjectName("postConfirmed");
    auto* postNotice = new QLabel(
        t("POST may create a server operation. No probing, segmented transfer or automatic retry. "
          "After pause, failure or restart, review the server result and explicitly submit again if needed.",
          "POST "
          "可能在服务器创建操作，不进行探测、分段或自动重试。暂停、失败或重启后，请先检查服务器结果，再按需明"
          "确重新提交。"));
    postNotice->setWordWrap(true);
    requestForm->addRow(t("Method", "请求方法"), impl_->httpMethod);
    requestForm->addRow(t("Content type", "内容类型"), impl_->postContentType);
    requestForm->addRow(t("Body", "请求体"), impl_->postBody);
    requestForm->addRow(impl_->postConfirmed);
    requestForm->addRow(postNotice);
    const auto requestIndex = tabs->addTab(requestTab, t("Request", "请求"));
    auto updateRequestMethod = [this] {
        const bool post = impl_->httpMethod->currentIndex() == 1;
        impl_->postContentType->setEnabled(post);
        impl_->postBody->setEnabled(post);
        impl_->postConfirmed->setEnabled(post);
        impl_->postConfirmed->setChecked(false);
        if (!post)
            impl_->postBody->clear();
    };
    connect(impl_->httpMethod, &QComboBox::currentIndexChanged, this, updateRequestMethod);
    connect(impl_->postContentType, &QComboBox::currentTextChanged, this,
            [this] { impl_->postConfirmed->setChecked(false); });
    connect(impl_->postBody, &QPlainTextEdit::textChanged, this,
            [this] { impl_->postConfirmed->setChecked(false); });
    updateRequestMethod();
    auto* proxyTab = new QWidget;
    auto* proxyForm = new QFormLayout(proxyTab);
    proxyForm->setSpacing(12);
    impl_->proxy = new QLineEdit(settings.value("proxy").toString());
    impl_->proxy->setObjectName("proxyEndpoint");
    impl_->proxy->setPlaceholderText(
        t("Empty: direct; http:// or socks5://host:port", "留空直连；http:// 或 socks5://主机:端口"));
    proxyForm->addRow(t("Proxy URL", "代理地址"), impl_->proxy);
    impl_->proxyUsername = new QLineEdit;
    impl_->proxyUsername->setObjectName("proxyUsername");
    impl_->proxyPassword = new QLineEdit;
    impl_->proxyPassword->setObjectName("proxyPassword");
    impl_->proxyPassword->setEchoMode(QLineEdit::Password);
    proxyForm->addRow(t("Proxy username", "代理用户名"), impl_->proxyUsername);
    proxyForm->addRow(t("Proxy password", "代理密码"), impl_->proxyPassword);
    impl_->proxyAuthenticationRequired =
        new QCheckBox(t("Require credentials before this task can start", "开始任务前必须提供代理凭据"));
    impl_->proxyAuthenticationRequired->setObjectName("proxyAuthenticationRequired");
    proxyForm->addRow(impl_->proxyAuthenticationRequired);
    const auto updateCredentialRequirement = [this] {
        const bool supplied =
            !impl_->proxyUsername->text().isEmpty() || !impl_->proxyPassword->text().isEmpty();
        if (supplied)
            impl_->proxyAuthenticationRequired->setChecked(true);
        impl_->proxyAuthenticationRequired->setEnabled(!supplied);
        impl_->updateStorage();
    };
    connect(impl_->proxyUsername, &QLineEdit::textChanged, this, updateCredentialRequirement);
    connect(impl_->proxyPassword, &QLineEdit::textChanged, this, updateCredentialRequirement);
    impl_->rememberProxy = new QCheckBox(
#ifdef _WIN32
        t("Save proxy credentials securely in Windows", "由 Windows 安全保存代理凭据")
#else
        t("Save proxy credentials with the system secret service", "由系统凭据服务安全保存代理凭据")
#endif
    );
    impl_->rememberProxy->setObjectName("rememberProxyCredentials");
    impl_->rememberProxy->setEnabled(false);
    proxyForm->addRow(impl_->rememberProxy);
    impl_->storageNotice = new QLabel(
        t("Saving is optional. Otherwise, reenter credentials after restarting. SOCKS5 resolves destinations "
          "through the proxy. Proxied BT uses TCP; HTTPS proxies are supported for direct files only.",
          "默认不保存凭据，重启后需重新输入。SOCKS5 由代理解析目标地址。BT 代理使用 TCP；"
          "HTTPS 代理仅支持直接文件下载。"));
    impl_->storageNotice->setTextFormat(Qt::PlainText);
    impl_->storageNotice->setWordWrap(true);
    proxyForm->addRow(impl_->storageNotice);
    connect(impl_->proxy, &QLineEdit::textEdited, this, [this] {
        impl_->proxyUsername->clear();
        impl_->proxyPassword->clear();
        impl_->storedProxy = false;
        impl_->rememberProxy->setChecked(false);
        if (impl_->proxy->text().trimmed().isEmpty())
            impl_->proxyAuthenticationRequired->setChecked(false);
        impl_->updateStorage();
    });
    tabs->addTab(proxyTab, t("Proxy", "代理"));
    auto* ftpTab = new QWidget;
    auto* ftpForm = new QFormLayout(ftpTab);
    ftpForm->setSpacing(12);
    impl_->ftpUsername = new QLineEdit;
    impl_->ftpUsername->setObjectName("ftpUsername");
    impl_->ftpUsername->setPlaceholderText(t("Empty for anonymous login", "留空使用匿名登录"));
    impl_->ftpPassword = new QLineEdit;
    impl_->ftpPassword->setObjectName("ftpPassword");
    impl_->ftpPassword->setEchoMode(QLineEdit::Password);
    ftpForm->addRow(t("Username", "用户名"), impl_->ftpUsername);
    ftpForm->addRow(t("Password", "密码"), impl_->ftpPassword);
    impl_->ftpTls =
        new QCheckBox(t("Require explicit TLS for ftp:// (AUTH TLS)", "ftp:// 必须使用显式 TLS（AUTH TLS）"));
    impl_->ftpActive = new QCheckBox(t("Active mode (default: passive)", "主动模式（默认被动）"));
    ftpForm->addRow(impl_->ftpTls);
    ftpForm->addRow(impl_->ftpActive);
    auto* caRow = new QWidget;
    auto* caLayout = new QHBoxLayout(caRow);
    caLayout->setContentsMargins(0, 0, 0, 0);
    impl_->ftpCa = new QLineEdit;
    impl_->ftpCa->setPlaceholderText(t("Optional private CA bundle", "可选：私有 CA 证书文件"));
    auto* caBrowse = new QPushButton(t("Browse…", "浏览…"));
    caLayout->addWidget(impl_->ftpCa);
    caLayout->addWidget(caBrowse);
    connect(caBrowse, &QPushButton::clicked, this, [this] {
        const auto file = QFileDialog::getOpenFileName(this, "CA", {}, "Certificates (*.pem *.crt);;All (*)");
        if (!file.isEmpty())
            impl_->ftpCa->setText(file);
    });
    ftpForm->addRow(t("CA bundle", "CA 证书"), caRow);
    auto* ftpNote = new QLabel(
        t("ftps:// uses implicit TLS. Certificates are always checked. FTP uses one data connection. "
          "Credentials are not saved; enter them again after restart. Without an expected SHA-256, "
          "resuming safely restarts the file. Plain FTP does not encrypt credentials.",
          "ftps:// 使用隐式 TLS，始终校验证书。FTP 使用单数据连接。账号密码不保存，重启后需重新输入。"
          "未提供预期 SHA-256 时，恢复任务会安全地重新下载。普通 FTP 不加密账号密码。"));
    ftpNote->setWordWrap(true);
    ftpForm->addRow(ftpNote);
    const auto ftpIndex = tabs->addTab(ftpTab, "FTP / FTPS");
    auto* sftpTab = new QWidget;
    auto* sftpForm = new QFormLayout(sftpTab);
    impl_->sftpHostKey = new QLineEdit;
    impl_->sftpHostKey->setObjectName("sftpHostKey");
    impl_->sftpHostKey->setPlaceholderText("SHA256:...");
    impl_->sftpUsername = new QLineEdit;
    impl_->sftpUsername->setObjectName("sftpUsername");
    impl_->sftpAuthentication = new QComboBox;
    impl_->sftpAuthentication->setObjectName("sftpAuthentication");
    impl_->sftpAuthentication->addItems({t("Password", "密码"), t("Private key", "私钥")});
    impl_->sftpPassword = new QLineEdit;
    impl_->sftpPassword->setObjectName("sftpPassword");
    impl_->sftpPassword->setEchoMode(QLineEdit::Password);
    impl_->sftpPrivateKey = new QLineEdit;
    impl_->sftpPrivateKey->setObjectName("sftpPrivateKey");
    auto* keyRow = new QHBoxLayout;
    keyRow->addWidget(impl_->sftpPrivateKey, 1);
    auto* chooseKey = new QPushButton(t("Browse…", "浏览…"));
    keyRow->addWidget(chooseKey);
    connect(chooseKey, &QPushButton::clicked, this, [this, t] {
        const auto path = QFileDialog::getOpenFileName(this, t("Local SSH private key", "本地 SSH 私钥"));
        if (!path.isEmpty())
            impl_->sftpPrivateKey->setText(path);
    });
    impl_->sftpKeyPassphrase = new QLineEdit;
    impl_->sftpKeyPassphrase->setObjectName("sftpKeyPassphrase");
    impl_->sftpKeyPassphrase->setEchoMode(QLineEdit::Password);
    sftpForm->addRow(t("Server SHA-256 fingerprint", "服务器 SHA-256 指纹"), impl_->sftpHostKey);
    sftpForm->addRow(t("Username", "用户名"), impl_->sftpUsername);
    sftpForm->addRow(t("Authentication", "认证方式"), impl_->sftpAuthentication);
    sftpForm->addRow(t("Password", "密码"), impl_->sftpPassword);
    sftpForm->addRow(t("Private-key file", "私钥文件"), keyRow);
    sftpForm->addRow(t("Key passphrase", "私钥口令"), impl_->sftpKeyPassphrase);
    auto* sftpNotice = new QLabel(t(
        "Obtain the server SHA-256 fingerprint from a trusted administrator or an already trusted host key. "
        "The fingerprint is checked before login. Username, password and key passphrase stay in memory; "
        "only the fingerprint, method and key path are saved. No SSH-agent or default-key fallback. "
        "Resume requires an expected SHA-256 file digest; otherwise a new transfer starts from zero.",
        "请从可信管理员或已信任的主机公钥获取服务器 SHA-256 "
        "指纹，登录前会先核对。用户名、密码和私钥口令仅存内存；"
        "只保存指纹、认证方式和密钥路径，不尝试 SSH 代理或默认密钥。续传需要已知的文件 "
        "SHA-256；否则重新从头下载。"));
    sftpNotice->setWordWrap(true);
    sftpForm->addRow(sftpNotice);
    auto updateSftpAuthentication = [this, chooseKey] {
        const bool key = impl_->sftpAuthentication->currentIndex() == 1;
        impl_->sftpPassword->setEnabled(!key);
        impl_->sftpPrivateKey->setEnabled(key);
        chooseKey->setEnabled(key);
        impl_->sftpKeyPassphrase->setEnabled(key);
    };
    connect(impl_->sftpAuthentication, &QComboBox::currentIndexChanged, this, updateSftpAuthentication);
    updateSftpAuthentication();
    const auto sftpIndex = tabs->addTab(sftpTab, "SFTP");
    auto* torrentTab = new QWidget;
    auto* torrentForm = new QFormLayout(torrentTab);
    torrentForm->setSpacing(14);
    impl_->torrentAll = new QCheckBox(t("Download all files", "下载全部文件"));
    impl_->torrentAll->setChecked(true);
    impl_->torrentAll->setObjectName("torrentAllFiles");
    impl_->torrentSeed = new QCheckBox(t("Continue seeding after download", "下载完成后继续做种"));
    impl_->torrentSeed->setObjectName("torrentSeedAfterDownload");
    impl_->torrentUpload = new QSpinBox;
    impl_->torrentUpload->setObjectName("torrentUploadLimit");
    impl_->torrentUpload->setRange(0, 1000000);
    impl_->torrentUpload->setSpecialValueText(t("Unlimited", "不限速"));
    impl_->torrentUpload->setSuffix(" KiB/s");
    torrentForm->addRow(impl_->torrentAll);
    torrentForm->addRow(impl_->torrentSeed);
    torrentForm->addRow(t("Upload limit", "上传限速"), impl_->torrentUpload);
    impl_->torrentSeedRatio = new QDoubleSpinBox;
    impl_->torrentSeedRatio->setObjectName("torrentSeedRatio");
    impl_->torrentSeedRatio->setDecimals(3);
    impl_->torrentSeedRatio->setRange(0, 1000);
    impl_->torrentSeedRatio->setSingleStep(0.1);
    impl_->torrentSeedRatio->setSpecialValueText(t("Disabled", "关闭"));
    torrentForm->addRow(t("Stop at share ratio", "分享率达到后停止"), impl_->torrentSeedRatio);
    impl_->torrentSeedSeconds = new QSpinBox;
    impl_->torrentSeedSeconds->setObjectName("torrentSeedSeconds");
    impl_->torrentSeedSeconds->setRange(0, 31536000);
    impl_->torrentSeedSeconds->setSpecialValueText(t("Disabled", "关闭"));
    impl_->torrentSeedSeconds->setSuffix(" s");
    torrentForm->addRow(t("Stop after active seeding", "累计做种时间达到后停止"), impl_->torrentSeedSeconds);
    impl_->torrentReplace = new QCheckBox(t("Replace original Trackers", "替换原始 Tracker 列表"));
    impl_->torrentReplace->setObjectName("torrentReplaceTrackers");
    torrentForm->addRow(impl_->torrentReplace);
    impl_->torrentTrackers = new QPlainTextEdit;
    impl_->torrentTrackers->setObjectName("torrentTrackers");
    impl_->torrentTrackers->setMaximumHeight(90);
    impl_->torrentTrackers->setPlaceholderText("https://tracker.example/announce");
    torrentForm->addRow(t("Trackers", "Tracker 列表"), impl_->torrentTrackers);
    impl_->torrentSubscriptions = new QPlainTextEdit;
    impl_->torrentSubscriptions->setObjectName("torrentSubscriptions");
    impl_->torrentSubscriptions->setMaximumHeight(75);
    impl_->torrentSubscriptions->setPlaceholderText("https://lists.example/trackers.txt");
    torrentForm->addRow(t("Tracker subscriptions", "Tracker 列表订阅"), impl_->torrentSubscriptions);
    impl_->torrentRefresh = new QSpinBox;
    impl_->torrentRefresh->setObjectName("torrentTrackerRefresh");
    impl_->torrentRefresh->setRange(1, 1440);
    impl_->torrentRefresh->setValue(60);
    impl_->torrentRefresh->setSuffix(" min");
    torrentForm->addRow(t("Refresh subscriptions", "订阅刷新间隔"), impl_->torrentRefresh);
    auto* torrentNote = new QLabel(
        t("Use a .torrent file or magnet link. Uncheck all files to obtain the file list first, then "
          "choose files in Details. Data is verified by pieces and published into a dedicated folder. "
          "BitTorrent uploads while downloading; continuing after completion is optional.",
          "支持 .torrent 文件与磁力链接。取消“下载全部文件”后，先获取文件列表，再在详情中选择文件。"
          "数据按分片校验并保存到独立目录。BT 下载期间会上传，完成后是否继续做种由你选择。"));
    torrentNote->setWordWrap(true);
    torrentForm->addRow(torrentNote);
    auto* policyNote = new QLabel(
        t("One Tracker URL per line, up to 256 combined; subscriptions accept up to 4 HTTP(S) text lists. "
          "Empty lists add nothing; Replace can clear originals. Private torrents cannot use subscriptions. "
          "When continuing seeding, either enabled stop limit completes the task. Ratio uses uploaded / "
          "selected bytes; time excludes pause and offline time. Pause and use Edit request to change these "
          "options.",
          "每行一个 Tracker 地址，合并后最多 256 个；最多订阅 4 个 HTTP(S) 文本列表。"
          "留空不添加地址；勾选替换可清空原始列表。私有种子不支持订阅。"
          "继续做种时，任一已启用的上限达到即完成任务。分享率为上传量 / 所选文件大小；"
          "时间不包含暂停及离线时间。暂停任务后通过编辑请求修改这些选项。"));
    policyNote->setWordWrap(true);
    torrentForm->addRow(policyNote);
    auto* torrentScroll = new QScrollArea;
    torrentScroll->setWidgetResizable(true);
    torrentScroll->setFrameShape(QFrame::NoFrame);
    torrentScroll->setWidget(torrentTab);
    const auto torrentIndex = tabs->addTab(torrentScroll, "BT / Magnet");
    auto* ed2kTab = new QWidget;
    auto* ed2kForm = new QFormLayout(ed2kTab);
    ed2kForm->setSpacing(14);
    ed2kForm->setFormAlignment(Qt::AlignTop);
    impl_->ed2kServers = new QPlainTextEdit;
    impl_->ed2kServers->setObjectName("ed2kServers");
    impl_->ed2kServers->setPlaceholderText("host:port");
    impl_->ed2kServers->setMaximumHeight(75);
    impl_->ed2kServers->setPlainText(QSettings().value("ed2kServers").toString());
    impl_->ed2kSources = new QPlainTextEdit;
    impl_->ed2kSources->setObjectName("ed2kSources");
    impl_->ed2kSources->setPlaceholderText("host:port");
    impl_->ed2kSources->setMaximumHeight(75);
    ed2kForm->addRow(t("Index servers", "索引服务器"), impl_->ed2kServers);
    ed2kForm->addRow(t("Direct sources", "直接来源"), impl_->ed2kSources);
    impl_->ed2kKadNodes = new QPlainTextEdit;
    impl_->ed2kKadNodes->setObjectName("ed2kKadNodes");
    impl_->ed2kKadNodes->setMaximumHeight(75);
    impl_->ed2kKadNodes->setPlaceholderText(
        t("IPv4:UDP-port; empty disables Kad", "IPv4:UDP端口；留空关闭 Kad"));
    impl_->ed2kKadNodes->setPlainText(QSettings().value("ed2kKadNodes").toString());
    ed2kForm->addRow(t("Kad bootstrap", "Kad 引导节点"), impl_->ed2kKadNodes);
    auto* loadKad = new QPushButton(t("Load local nodes.dat…", "读取本地 nodes.dat…"));
    loadKad->setObjectName("loadKadNodes");
    ed2kForm->addRow(loadKad);
    connect(loadKad, &QPushButton::clicked, this, [this, t] {
        const auto filename = QFileDialog::getOpenFileName(this, t("Kad bootstrap file", "Kad 引导节点文件"),
                                                           {}, "Nodes (*.dat)");
        if (filename.isEmpty())
            return;
        try {
            QFile file(filename);
            if (!file.open(QIODevice::ReadOnly))
                throw std::runtime_error("Cannot read Kad bootstrap file.");
            const auto bytes = file.read(1024 * 1024 + 1);
            auto nodes =
                parseKadBootstrapFile(std::span(reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                                static_cast<std::size_t>(bytes.size())));
            const auto available = nodes.size();
            std::mt19937 random(QRandomGenerator::global()->generate());
            std::shuffle(nodes.begin(), nodes.end(), random);
            if (nodes.size() > maxEd2kSources)
                nodes.resize(maxEd2kSources);
            impl_->ed2kKadNodes->setPlainText(QString::fromStdString(formatEd2kEndpointList(nodes)));
            QMessageBox::information(
                this, t("Kad bootstrap", "Kad 引导节点"),
                t("Selected %1 of %2 supported contacts. Review before adding; direct UDP only.",
                  "从 %2 个有效节点中选取了 %1 个。添加前请检查；仅通过直连 UDP。")
                    .arg(nodes.size())
                    .arg(available));
        } catch (const std::exception& error) {
            QMessageBox::warning(this, t("Kad bootstrap", "Kad 引导节点"), QString::fromUtf8(error.what()));
        }
    });
    auto* ed2kNote =
        new QLabel(t("One host:port per line, up to 64 of each. Server links are also accepted here. "
                     "Configure a server, direct source or Kad nodes; links may already contain sources. "
                     "Validated servers are remembered for new tasks. Direct sources belong to this task. "
                     "Kad nodes explicitly enable direct UDP source lookup; clear them when using a proxy. "
                     "No incoming callbacks, uploading or required encryption.",
                     "每行一个主机:端口，每类最多 64 个。服务器栏也接受服务器链接。"
                     "请配置服务器、直接来源或 Kad 节点；文件链接也可自带来源。"
                     "验证后的服务器会用于新任务，直接来源仅用于当前任务。"
                     "填写 Kad 节点启用直连 UDP 查源；使用代理时请清空。"
                     "不支持入站回调、上传或强制加密。"));
    ed2kNote->setWordWrap(true);
    ed2kForm->addRow(ed2kNote);
    auto* ed2kScroll = new QScrollArea;
    ed2kScroll->setWidgetResizable(true);
    ed2kScroll->setFrameShape(QFrame::NoFrame);
    ed2kScroll->setWidget(ed2kTab);
    const auto ed2kIndex = tabs->addTab(ed2kScroll, "ED2K");
    auto* mediaTab = new QWidget;
    auto* mediaForm = new QFormLayout(mediaTab);
    mediaForm->setSizeConstraint(QLayout::SetMinimumSize);
    mediaForm->setSpacing(12);
    impl_->media =
        new QCheckBox(t("Download webpage video, audio, HLS or DASH", "下载网页视频、音频、HLS 或 DASH"));
    impl_->media->setObjectName("mediaDownload");
    mediaForm->addRow(impl_->media);
    impl_->selection = new ui::MediaSelectionWidget(
        chinese, [this] { return MediaInspectionRequest{specification(), impl_->mediaTaskId, queueId()}; });
    impl_->selection->setEnabled(false);
    mediaForm->addRow(impl_->selection);
    impl_->origins =
        new ui::MediaOriginsWidget(chinese, [this] { return impl_->url->text().trimmed().toStdString(); });
    auto* accessTab = new QWidget;
    auto* accessForm = new QFormLayout(accessTab);
    accessForm->setSizeConstraint(QLayout::SetMinimumSize);
    accessForm->setSpacing(12);
    accessForm->addRow(impl_->origins);
    connect(impl_->origins, &ui::MediaOriginsWidget::changed, impl_->selection,
            &ui::MediaSelectionWidget::invalidate);
    auto tool = [&](QFormLayout* form, QLineEdit*& field, const QString& label, const QString& key,
                    const QString& program) {
        auto* row = new QWidget;
        auto* line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        field = new QLineEdit(settings.value(key, QStandardPaths::findExecutable(program)).toString());
        line->addWidget(field);
        auto* pick = new QPushButton(t("Locate…", "选择…"));
        line->addWidget(pick);
        connect(pick, &QPushButton::clicked, this, [this, field] {
            auto file = QFileDialog::getOpenFileName(this, windowTitle(), {},
#ifdef _WIN32
                                                     "Executable (*.exe)"
#else
                                                    "Executable (*)"
#endif
            );
            if (!file.isEmpty())
                field->setText(file);
        });
        form->addRow(label, row);
    };
    tool(mediaForm, impl_->downloader, t("Media parser", "媒体解析组件"), "mediaDownloader", "yt-dlp");
    tool(accessForm, impl_->muxer, t("Media processor", "媒体处理组件"), "mediaMuxer", "ffmpeg");
    auto* note = new QLabel(
        t("Missing components? Open Tools → Media support. Inspect URLs for actual formats. "
          "Source Cookie/Authorization and custom headers apply only to this source origin; "
          "approve additional origins in the list with separate credentials when needed. Credentials remain "
          "in memory. "
          "Resuming media safely restarts its output.",
          "缺少组件时，可从“工具 → "
          "媒体支持”安装。可探测实际格式，支持代理登录。来源 Cookie／Authorization 和自定义头"
          "仅用于当前来源的同协议、主机和端口；其他来源需在列表中授权并单独填写登录材料。凭据仅保留在内存中。"
          "继续媒体任务时会安全地重新下载。"));
    note->setWordWrap(true);
    mediaForm->addRow(note);
    auto* mediaScroll = new QScrollArea;
    mediaScroll->setWidgetResizable(true);
    mediaScroll->setFrameShape(QFrame::NoFrame);
    mediaScroll->setWidget(mediaTab);
    tabs->addTab(mediaScroll, t("Media", "媒体"));
    auto* accessScroll = new QScrollArea;
    accessScroll->setWidgetResizable(true);
    accessScroll->setFrameShape(QFrame::NoFrame);
    accessScroll->setWidget(accessTab);
    tabs->addTab(accessScroll, t("Media access", "媒体访问"));
    auto* liveTab = new QWidget;
    auto* liveForm = new QFormLayout(liveTab);
    liveForm->setSpacing(12);
    impl_->live = new QCheckBox(t("Record a direct live stream", "录制直播直链"));
    impl_->live->setObjectName("liveRecording");
    liveForm->addRow(impl_->live);
    impl_->liveFormat = new QComboBox;
    impl_->liveFormat->setObjectName("liveFormat");
    impl_->liveFormat->addItems({"HLS → MPEG-TS (.ts)", "HTTP-FLV (.flv)", "DASH → MP4 (.mp4)",
                                 "RTMP / RTMPS (.flv)", "RTSP / RTSPS (.flv)"});
    liveForm->addRow(t("Stream format", "直播格式"), impl_->liveFormat);
    impl_->liveDuration = new QSpinBox;
    impl_->liveDuration->setObjectName("liveDuration");
    impl_->liveDuration->setRange(1, 172800);
    impl_->liveDuration->setValue(3600);
    impl_->liveDuration->setSuffix(t(" seconds", " 秒"));
    liveForm->addRow(t("Maximum duration", "最长录制时长"), impl_->liveDuration);
    impl_->liveSize = new QSpinBox;
    impl_->liveSize->setObjectName("liveMaxMiB");
    impl_->liveSize->setRange(1, 1048576);
    impl_->liveSize->setValue(1024);
    impl_->liveSize->setSuffix(" MiB");
    liveForm->addRow(t("Maximum file size", "最大文件大小"), impl_->liveSize);
    connect(impl_->liveSize, &QSpinBox::valueChanged, this,
            [this](int mib) { impl_->exactLiveBytes = static_cast<std::int64_t>(mib) * 1024 * 1024; });
    impl_->rtspUsername = new QLineEdit;
    impl_->rtspUsername->setObjectName("rtspUsername");
    impl_->rtspPassword = new QLineEdit;
    impl_->rtspPassword->setObjectName("rtspPassword");
    impl_->rtspPassword->setEchoMode(QLineEdit::Password);
    liveForm->addRow(t("Source username", "来源用户名"), impl_->rtspUsername);
    liveForm->addRow(t("Source password", "来源密码"), impl_->rtspPassword);
    auto* liveNote = new QLabel;
    liveNote->setWordWrap(true);
    liveForm->addRow(liveNote);
    tabs->addTab(liveTab, t("Live recording", "直播录制"));
    tabs->setObjectName("downloadOptionsTabs");
    for (auto* field :
         {impl_->url, impl_->referrer, impl_->agent, impl_->cookie, impl_->authorization, impl_->proxy,
          impl_->proxyUsername, impl_->proxyPassword, impl_->downloader, impl_->muxer})
        connect(field, &QLineEdit::textChanged, impl_->selection, &ui::MediaSelectionWidget::invalidate);
    connect(impl_->headers, &QPlainTextEdit::textChanged, impl_->selection,
            &ui::MediaSelectionWidget::invalidate);
    connect(impl_->originAuthenticationRequired, &QCheckBox::toggled, impl_->selection,
            &ui::MediaSelectionWidget::invalidate);
    connect(impl_->proxyAuthenticationRequired, &QCheckBox::toggled, impl_->selection,
            &ui::MediaSelectionWidget::invalidate);
    connect(impl_->queue, &QComboBox::currentIndexChanged, impl_->selection,
            &ui::MediaSelectionWidget::invalidate);
    connect(impl_->media, &QCheckBox::toggled, impl_->selection, &QWidget::setEnabled);
    auto updateProtocol = [this, tabs, ftpIndex, sftpIndex, torrentIndex, ed2kIndex, requestIndex] {
        const bool ftp = isFtpUrl(impl_->url->text().trimmed().toStdString());
        const bool sftp = isSftpUrl(impl_->url->text().trimmed().toStdString());
        const bool torrent = isTorrentUrl(impl_->url->text().trimmed().toStdString());
        const bool ed2k = isEd2kUrl(impl_->url->text().trimmed().toStdString());
        tabs->setTabEnabled(ed2kIndex, ed2k);
        if (ed2k)
            impl_->media->setChecked(false);
        tabs->setTabEnabled(ftpIndex, ftp);
        tabs->setTabEnabled(sftpIndex, sftp);
        if (!sftp) {
            impl_->sftpUsername->clear();
            impl_->sftpPassword->clear();
            impl_->sftpKeyPassphrase->clear();
        }
        if ((ftp || sftp || torrent || ed2k) && impl_->live->isChecked())
            impl_->live->setChecked(false);
        tabs->setTabEnabled(torrentIndex, torrent);
        const bool http =
            !ftp && !sftp && !torrent && !ed2k && !impl_->media->isChecked() && !impl_->live->isChecked();
        tabs->setTabEnabled(requestIndex, http);
        impl_->postConfirmed->setChecked(false);
        if (!http) {
            impl_->httpMethod->setCurrentIndex(0);
            impl_->postBody->clear();
        }
        impl_->media->setEnabled(!ftp && !sftp && !torrent && !ed2k);
        impl_->live->setEnabled(!ftp && !sftp && !torrent && !ed2k);
        impl_->connections->setEnabled(ed2k || (!ftp && !sftp && !torrent));
        impl_->referrer->setEnabled(!ftp && !sftp && !torrent && !ed2k);
        impl_->cookie->setEnabled(!ftp && !sftp && !torrent && !ed2k);
        impl_->authorization->setEnabled(!ftp && !sftp && !torrent && !ed2k);
        impl_->headers->setEnabled(!ftp && !sftp && !torrent && !ed2k);
        impl_->checksum->setEnabled(!torrent);
    };
    connect(impl_->url, &QLineEdit::textChanged, this,
            [updateProtocol](const QString&) { updateProtocol(); });
    connect(impl_->media, &QCheckBox::toggled, this, [updateProtocol] { updateProtocol(); });
    connect(impl_->media, &QCheckBox::toggled, this, [this](bool enabled) {
        if (enabled)
            impl_->live->setChecked(false);
    });
    auto updateLive = [this, liveNote, liveForm, t] {
        const bool enabled = impl_->live->isChecked();
        liveForm->setRowVisible(impl_->rtspUsername, enabled && impl_->liveFormat->currentIndex() == 4);
        liveForm->setRowVisible(impl_->rtspPassword, enabled && impl_->liveFormat->currentIndex() == 4);
        QString note;
        switch (impl_->liveFormat->currentIndex()) {
        case 0:
            note =
                t("Use a direct HLS playlist. Ordinary TS and non-DRM AES-128 TS need no media component. "
                  "fMP4, discontinuities and separate audio with a matching program clock need a trusted "
                  "local processor under Media access. Approve additional origins there. Low-latency "
                  "HLS uses complete segments; partial/delta playlists and DRM are unsupported.",
                  "填写 HLS 播放列表直链。普通 TS 和非 DRM 的 AES-128 TS 无需媒体组件；"
                  "fMP4、不连续片段及节目时钟对齐的独立音轨需在“媒体访问”选择可信本地处理组件，"
                  "额外来源也需在该页授权。低延迟 HLS 仅下载完整分片，不支持部分分片、增量播放列表或 DRM。");
            break;
        case 1:
            note = t("Use a direct HTTP-FLV stream. Complete FLV tags are saved without a media component. "
                     "Enter source login under Request and approve additional origins under Media access.",
                     "填写 HTTP-FLV 直播直链，无需媒体组件，按完整 FLV 标签保存。"
                     "来源登录信息在“请求”中填写，额外来源在“媒体访问”中授权。");
            break;
        case 2:
            note =
                t("Use a clear fMP4 DASH manifest and select a trusted local processor under Media access. "
                  "Single stable periods and complete aligned tracks are supported; DRM, changing periods "
                  "and low-latency partial units are unsupported. Approve additional origins explicitly.",
                  "填写非加密 fMP4 DASH 清单，并在“媒体访问”选择可信本地处理组件。"
                  "支持稳定的单节目时段和完整对齐音视频；不支持 DRM、变更节目时段或低延迟部分分片。"
                  "额外来源需明确授权。");
            break;
        case 3:
            note = t("Use an RTMP/RTMPS app/stream address with classic AVC video and AAC/MP3 audio. "
                     "No media component or HTTP headers are used. TLS verification and the selected proxy "
                     "remain active. RTMPE, RTMPT and vendor-specific authentication are unsupported.",
                     "填写 RTMP/RTMPS 的 app/stream 地址，支持传统 AVC 视频及 AAC/MP3 音频。"
                     "无需媒体组件，不使用 HTTP 请求头；保留 TLS 校验和所选代理。"
                     "不支持 RTMPE、RTMPT 或厂商私有认证。");
            break;
        case 4:
            note = t("Use a direct RTSP/RTSPS TCP stream with H.264 and AAC/G.711. Optional source login "
                     "stays in memory and must be reentered after restart. Audio/video clocks must align "
                     "through RTP-Info or RTCP. TLS verification and the selected proxy remain active. "
                     "UDP, HEVC and SRTP media encryption are unsupported, including RTSPS sources requiring "
                     "SRTP.",
                     "填写 RTSP/RTSPS 的 TCP 直链，支持 H.264 与 AAC/G.711。可选来源登录信息仅保存在内存，"
                     "重启后需重新填写。音视频需通过 RTP-Info 或 RTCP 对齐时钟；保留 TLS 校验和所选代理。"
                     "不支持 UDP、HEVC 或 SRTP 媒体加密，包括要求 SRTP 的 RTSPS 来源。");
            break;
        }
        liveNote->setText(
            note + "\n\n" +
            t("Right-click an active task to finish and save. Limits keep complete media; pause/cancel "
              "never publishes, and resume begins a new recording.",
              "右键活动任务可结束并保存。达到上限时保留完整媒体；暂停／取消不发布文件，继续任务重新录制。"));
        for (QWidget* widget :
             {static_cast<QWidget*>(impl_->liveFormat), static_cast<QWidget*>(impl_->liveDuration),
              static_cast<QWidget*>(impl_->liveSize)})
            widget->setEnabled(enabled);
        if (!enabled)
            return;
        impl_->media->setChecked(false);
        QFileInfo file(impl_->destination->text());
        if (!file.fileName().isEmpty())
            impl_->destination->setText(file.dir().filePath(
                file.completeBaseName() + (impl_->liveFormat->currentIndex() == 0   ? ".ts"
                                           : impl_->liveFormat->currentIndex() == 2 ? ".mp4"
                                                                                    : ".flv")));
    };
    connect(impl_->live, &QCheckBox::toggled, this, [updateLive, updateProtocol] {
        updateLive();
        updateProtocol();
    });
    connect(impl_->liveFormat, &QComboBox::currentIndexChanged, this, [updateLive] { updateLive(); });
    updateLive();
    for (auto* field : {impl_->cookie, impl_->authorization, impl_->referrer, impl_->agent, impl_->proxy,
                        impl_->proxyUsername, impl_->proxyPassword})
        connect(field, &QLineEdit::textChanged, this, [this] { impl_->postConfirmed->setChecked(false); });
    connect(impl_->headers, &QPlainTextEdit::textChanged, this,
            [this] { impl_->postConfirmed->setChecked(false); });
    for (auto* flag : {impl_->originAuthenticationRequired, impl_->proxyAuthenticationRequired})
        connect(flag, &QCheckBox::toggled, this, [this] { impl_->postConfirmed->setChecked(false); });
    updateProtocol();
    const auto updateSourceRequirement = [this] {
        const auto source = impl_->url->text().toStdString();
        const bool torrent = isTorrentUrl(source) || isEd2kUrl(source);
        const bool material =
            isFtpUrl(source)
                ? (!impl_->ftpUsername->text().isEmpty() || !impl_->ftpPassword->text().isEmpty())
                : (!impl_->cookie->text().isEmpty() || !impl_->authorization->text().isEmpty() ||
                   !impl_->headers->toPlainText().trimmed().isEmpty());
        if (torrent)
            impl_->originAuthenticationRequired->setChecked(false);
        else if (material || isSftpUrl(source))
            impl_->originAuthenticationRequired->setChecked(true);
        impl_->originAuthenticationRequired->setEnabled(!torrent && !material && !isSftpUrl(source));
    };
    for (auto* field :
         {impl_->cookie, impl_->authorization, impl_->ftpUsername, impl_->ftpPassword, impl_->url})
        connect(field, &QLineEdit::textChanged, this, updateSourceRequirement);
    connect(impl_->headers, &QPlainTextEdit::textChanged, this, updateSourceRequirement);
    updateSourceRequirement();
    auto updateMedia = [this] {
        if (!impl_->media->isChecked())
            return;
        auto path = QFileInfo(impl_->destination->text());
        impl_->destination->setText(
            QDir(path.absolutePath())
                .filePath(path.completeBaseName() + "." +
                          QString::fromStdString(mediaContainerExtension(
                              impl_->selection->selection().container, impl_->selection->audioOnly()))));
        if (impl_->category->currentText() == "General")
            impl_->category->setCurrentText(impl_->selection->audioOnly() ? "Music" : "Video");
    };
    connect(impl_->media, &QCheckBox::toggled, this, [updateMedia](bool) { updateMedia(); });
    connect(impl_->selection, &ui::MediaSelectionWidget::changed, this, updateMedia);
    auto* buttons = new QDialogButtonBox;
    auto* add = buttons->addButton(t("Add download", "添加下载"), QDialogButtonBox::AcceptRole);
    add->setDefault(true);
    add->setObjectName("confirmDownload");
    buttons->addButton(t("Cancel", "取消"), QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [this, t] {
        DownloadSpec spec;
        try {
            spec = specification();
        } catch (const std::exception& error) {
            QMessageBox::warning(this, t("Check download", "请检查下载信息"),
                                 QString::fromUtf8(error.what()));
            return;
        }
        auto error = validateSpec(spec);
        if (error.empty() && impl_->live->isChecked() && impl_->liveFormat->currentIndex() == 3 &&
            !(spec.url.starts_with("rtmp://") || spec.url.starts_with("rtmps://")))
            error = "RTMP recording requires an RTMP or RTMPS app/stream address.";
        if (error.empty() && impl_->live->isChecked() && impl_->liveFormat->currentIndex() == 4 &&
            !(spec.url.starts_with("rtsp://") || spec.url.starts_with("rtsps://")))
            error = "RTSP recording requires an RTSP or RTSPS source address.";
        if (error.empty() && isEd2kUrl(spec.url) && !spec.startPaused && spec.ed2k.servers.empty() &&
            spec.ed2k.sources.empty() && spec.ed2k.kadNodes.empty() &&
            parseEd2kFileLink(spec.url).sources.empty())
            error = "Configure an ED2K index server, direct source or Kad nodes, or add this task paused.";
        if (error.empty() && !spec.startPaused)
            error = validateMediaOrigins(spec, true);
        if (error.empty() && !spec.startPaused)
            error = validateHttpRequest(spec.httpRequest, true);
        if (impl_->stop->isChecked() && spec.stopAt <= std::max<std::int64_t>(unixTime(), spec.scheduledAt))
            error = "Stop time must be after the start time.";
        if (!error.empty()) {
            QMessageBox::warning(this, t("Check download", "请检查下载信息"), QString::fromStdString(error));
            return;
        }
        if ((spec.kind == maskpilot::TransferKind::Media) &&
            (!QFileInfo(impl_->downloader->text()).isExecutable() ||
             !QFileInfo(impl_->muxer->text()).isExecutable())) {
            QMessageBox::warning(this, t("Media support", "媒体支持"),
                                 t("Locate both components, or install them from Tools → Media support.",
                                   "请选择两个媒体组件，或从“工具 → 媒体支持”安装。"));
            return;
        }
        if ((spec.kind == maskpilot::TransferKind::Media)) {
            QSettings current;
            current.setValue("mediaDownloader", impl_->downloader->text());
            current.setValue("mediaMuxer", impl_->muxer->text());
        }
        if (isEd2kUrl(spec.url)) {
            QSettings().setValue("ed2kServers",
                                 QString::fromStdString(formatEd2kEndpointList(spec.ed2k.servers)));
            QSettings().setValue("ed2kKadNodes",
                                 QString::fromStdString(formatEd2kEndpointList(spec.ed2k.kadNodes)));
        }
        accept();
    });
    impl_->url->setFocus();
}
AddDownloadDialog::~AddDownloadDialog() = default;
DownloadSpec AddDownloadDialog::specification() const {
    DownloadSpec s;
    s.mirrors.urls = parseMirrorUrls(impl_->mirrorUrls->toPlainText().toStdString());
    if (!impl_->mirrorBytes->text().trimmed().isEmpty()) {
        bool valid = false;
        s.mirrors.expectedBytes = impl_->mirrorBytes->text().trimmed().toLongLong(&valid);
        if (!valid || s.mirrors.expectedBytes < 0 || s.mirrors.expectedBytes > 9007199254740991LL)
            throw std::invalid_argument("Enter an exact nonnegative mirror file size or leave it empty.");
    }
    s.maxStoredBytes = impl_->maxStoredBytes;
    s.sameOriginRedirectOnly = impl_->sameOriginRedirectOnly;
    s.url = impl_->url->text().trimmed().toStdString();
    s.destination = nativePath(impl_->destination->text().trimmed());
    s.category = impl_->category->currentText().trimmed().toStdString();
    s.connections = impl_->connections->value();
    s.speedLimit = static_cast<std::int64_t>(impl_->speed->value()) * 1024;
    s.priority = impl_->priority->value();
    s.startPaused = impl_->paused->isChecked();
    s.scheduledAt = impl_->schedule->isChecked() ? impl_->startTime->dateTime().toSecsSinceEpoch() : 0;
    s.stopAt = impl_->stop->isChecked() ? impl_->stopTime->dateTime().toSecsSinceEpoch() : 0;
    s.referrer = impl_->referrer->text().toStdString();
    s.userAgent = impl_->agent->text().toStdString();
    s.proxy = impl_->proxy->text().trimmed().toStdString();
    s.proxyUsername = impl_->proxyUsername->text().toStdString();
    s.proxyPassword = impl_->proxyPassword->text().toStdString();
    s.proxyAuthenticationRequired = impl_->proxyAuthenticationRequired->isChecked() ||
                                    !s.proxyUsername.empty() || !s.proxyPassword.empty();
    s.cookie = impl_->cookie->text().toStdString();
    s.authorization = impl_->authorization->text().toStdString();
    s.originAuthenticationRequired = impl_->originAuthenticationRequired->isChecked();
    s.expectedSha256 = impl_->checksum->text().trimmed().toStdString();
    s.kind = impl_->media->isChecked() ? maskpilot::TransferKind::Media : maskpilot::TransferKind::Http;
    impl_->origins->writeTo(s);
    s.audioOnly = impl_->selection->audioOnly();
    s.mediaFormat = impl_->selection->legacyFormat();
    if (s.kind == TransferKind::Media)
        s.mediaSelection = impl_->selection->selection();
    if (impl_->live->isChecked()) {
        s.kind = TransferKind::Live;
        s.audioOnly = false;
        s.live.format = impl_->liveFormat->currentIndex() >= 3
                            ? LiveFormat::Flv
                            : static_cast<LiveFormat>(impl_->liveFormat->currentIndex());
        s.live.durationSeconds = impl_->liveDuration->value();
        s.live.maxBytes = impl_->exactLiveBytes;
        if (impl_->liveFormat->currentIndex() == 4 &&
            (!impl_->rtspUsername->text().isEmpty() || !impl_->rtspPassword->text().isEmpty())) {
            if (impl_->rtspUsername->text().isEmpty() || impl_->rtspUsername->text().contains(':'))
                throw std::invalid_argument("Enter an RTSP username without a colon.");
            s.authorization =
                "Basic " + (impl_->rtspUsername->text().toUtf8() + ':' + impl_->rtspPassword->text().toUtf8())
                               .toBase64()
                               .toStdString();
            s.originAuthenticationRequired = true;
        }
    }
    s.mediaDownloader = nativePath(impl_->downloader->text());
    s.mediaMuxer = nativePath(impl_->muxer->text());
    for (const auto& line : impl_->headers->toPlainText().split('\n', Qt::SkipEmptyParts)) {
        auto colon = line.indexOf(':');
        if (colon <= 0) {
            s.headers.emplace_back("Invalid header name", "");
            continue;
        }
        s.headers.emplace_back(line.left(colon).trimmed().toStdString(),
                               line.mid(colon + 1).trimmed().toStdString());
    }
    if (isFtpUrl(s.url)) {
        s.kind = maskpilot::TransferKind::Ftp;
        s.referrer.clear();
        s.cookie.clear();
        s.authorization.clear();
        s.headers.clear();
        s.ftpUsername = impl_->ftpUsername->text().toStdString();
        s.ftpPassword = impl_->ftpPassword->text().toStdString();
        s.ftpExplicitTls = impl_->ftpTls->isChecked();
        s.ftpActiveMode = impl_->ftpActive->isChecked();
        s.ftpCaBundle = nativePath(impl_->ftpCa->text().trimmed());
    }
    if (isTorrentUrl(s.url)) {
        s.kind = TransferKind::BitTorrent;
        s.referrer.clear();
        s.cookie.clear();
        s.authorization.clear();
        s.headers.clear();
        s.expectedSha256.clear();
        s.torrent.allFiles = impl_->torrentAll->isChecked();
        s.torrent.seedAfterDownload = impl_->torrentSeed->isChecked();
        s.torrent.uploadLimit = static_cast<std::int64_t>(impl_->torrentUpload->value()) * 1024;
        s.torrent.trackers = parseTorrentTrackerList(impl_->torrentTrackers->toPlainText().toStdString());
        s.torrent.trackerSubscriptions =
            parseTorrentTrackerList(impl_->torrentSubscriptions->toPlainText().toStdString(), true);
        s.torrent.replaceTrackers = impl_->torrentReplace->isChecked();
        s.torrent.trackerRefreshMinutes = impl_->torrentRefresh->value();
        s.torrent.seedRatioPermille = static_cast<int>(std::llround(impl_->torrentSeedRatio->value() * 1000));
        s.torrent.seedSeconds = impl_->torrentSeedSeconds->value();
        if (s.url == impl_->torrentSource) {
            s.torrent.metadata = impl_->torrentMetadata;
            if (!s.torrent.allFiles)
                s.torrent.selectedFiles = impl_->torrentSelection;
        }
    }
    if (isSftpUrl(s.url)) {
        s.kind = TransferKind::Sftp;
        s.connections = 1;
        s.referrer.clear();
        s.cookie.clear();
        s.authorization.clear();
        s.headers.clear();
        s.sftp.hostKeySha256 = impl_->sftpHostKey->text().trimmed().toStdString();
        s.sftp.username = impl_->sftpUsername->text().toUtf8().toStdString();
        s.sftp.authentication = static_cast<SftpAuthentication>(impl_->sftpAuthentication->currentIndex());
        if (s.sftp.authentication == SftpAuthentication::Password)
            s.sftp.password = impl_->sftpPassword->text().toUtf8().toStdString();
        else {
            s.sftp.privateKeyFile = nativePath(impl_->sftpPrivateKey->text().trimmed());
            s.sftp.keyPassphrase = impl_->sftpKeyPassphrase->text().toUtf8().toStdString();
        }
    }
    if (isEd2kUrl(s.url)) {
        s.kind = TransferKind::Ed2k;
        s.referrer.clear();
        s.cookie.clear();
        s.authorization.clear();
        s.headers.clear();
        s.originAuthenticationRequired = false;
        s.audioOnly = false;
        s.ed2k.servers = parseEd2kEndpointList(impl_->ed2kServers->toPlainText().toStdString(), true);
        s.ed2k.sources = parseEd2kEndpointList(impl_->ed2kSources->toPlainText().toStdString());
        s.ed2k.kadNodes = parseEd2kEndpointList(impl_->ed2kKadNodes->toPlainText().toStdString());
    }
    s.originAuthenticationRequired = s.originAuthenticationRequired || hasOriginMaterial(s);
    if (s.kind != TransferKind::Media)
        s.mediaSelection = {};
    if (sourceKind(s) == TransferKind::Http && impl_->httpMethod->currentIndex() == 1) {
        s.httpRequest.method = HttpMethod::Post;
        s.httpRequest.contentType = impl_->postContentType->currentText().trimmed().toStdString();
        s.httpRequest.body = impl_->postBody->toPlainText().toUtf8().toStdString();
        s.httpRequest.bodyProvided = impl_->postConfirmed->isChecked();
    }
    return s;
}
void AddDownloadDialog::setSpecification(const DownloadSpec& spec) {
    impl_->maxStoredBytes = spec.maxStoredBytes;
    impl_->mirrorUrls->setPlainText(QString::fromStdString(formatMirrorUrls(spec.mirrors.urls)));
    impl_->mirrorBytes->setText(spec.mirrors.expectedBytes >= 0 ? QString::number(spec.mirrors.expectedBytes)
                                                                : QString{});
    impl_->sameOriginRedirectOnly = spec.sameOriginRedirectOnly;
    const QSignalBlocker selectionBlock(impl_->selection);
    impl_->selection->invalidate();
    impl_->url->setText(QString::fromStdString(spec.url));
    impl_->ed2kServers->setPlainText(QString::fromStdString(formatEd2kEndpointList(spec.ed2k.servers)));
    impl_->ed2kSources->setPlainText(QString::fromStdString(formatEd2kEndpointList(spec.ed2k.sources)));
    impl_->ed2kKadNodes->setPlainText(QString::fromStdString(formatEd2kEndpointList(spec.ed2k.kadNodes)));
    impl_->category->setCurrentText(QString::fromStdString(spec.category));
    impl_->connections->setValue(spec.connections);
    impl_->speed->setValue(static_cast<int>(std::min<std::int64_t>(1000000, spec.speedLimit / 1024)));
    impl_->priority->setValue(spec.priority);
    impl_->paused->setChecked(spec.startPaused);
    impl_->schedule->setChecked(spec.scheduledAt > 0);
    impl_->stop->setChecked(spec.stopAt > 0);
    if (spec.scheduledAt > 0)
        impl_->startTime->setDateTime(QDateTime::fromSecsSinceEpoch(spec.scheduledAt));
    if (spec.stopAt > 0)
        impl_->stopTime->setDateTime(QDateTime::fromSecsSinceEpoch(spec.stopAt));
    impl_->referrer->setText(QString::fromStdString(spec.referrer));
    impl_->agent->setText(QString::fromStdString(spec.userAgent));
    impl_->proxy->setText(QString::fromStdString(spec.proxy));
    impl_->proxyUsername->setText(QString::fromStdString(spec.proxyUsername));
    impl_->proxyPassword->setText(QString::fromStdString(spec.proxyPassword));
    impl_->proxyAuthenticationRequired->setChecked(
        spec.proxyAuthenticationRequired || !spec.proxyUsername.empty() || !spec.proxyPassword.empty());
    impl_->cookie->setText(QString::fromStdString(spec.cookie));
    impl_->authorization->setText(QString::fromStdString(spec.authorization));
    impl_->rtspUsername->clear();
    impl_->rtspPassword->clear();
    if ((spec.url.starts_with("rtsp://") || spec.url.starts_with("rtsps://")) &&
        spec.authorization.starts_with("Basic ")) {
        const auto raw = QByteArray::fromBase64Encoding(
            QByteArray::fromStdString(spec.authorization.substr(6)), QByteArray::AbortOnBase64DecodingErrors);
        if (raw && raw.decoded.indexOf(':') > 0) {
            const auto colon = raw.decoded.indexOf(':');
            impl_->rtspUsername->setText(QString::fromUtf8(raw.decoded.left(colon)));
            impl_->rtspPassword->setText(QString::fromUtf8(raw.decoded.mid(colon + 1)));
        }
    }
    impl_->checksum->setText(QString::fromStdString(spec.expectedSha256));
    impl_->ftpUsername->setText(QString::fromStdString(spec.ftpUsername));
    impl_->ftpPassword->setText(QString::fromStdString(spec.ftpPassword));
    impl_->ftpTls->setChecked(spec.ftpExplicitTls);
    impl_->ftpActive->setChecked(spec.ftpActiveMode);
    impl_->ftpCa->setText(QString::fromStdU16String(spec.ftpCaBundle.u16string()));
    impl_->torrentSource = spec.url;
    impl_->torrentMetadata = spec.torrent.metadata;
    impl_->torrentSelection = spec.torrent.selectedFiles;
    impl_->torrentAll->setChecked(spec.torrent.allFiles);
    impl_->torrentSeed->setChecked(spec.torrent.seedAfterDownload);
    impl_->torrentUpload->setValue(static_cast<int>(spec.torrent.uploadLimit / 1024));
    impl_->torrentTrackers->setPlainText(
        QString::fromStdString(formatTorrentTrackerList(spec.torrent.trackers)));
    impl_->torrentSubscriptions->setPlainText(
        QString::fromStdString(formatTorrentTrackerList(spec.torrent.trackerSubscriptions)));
    impl_->torrentReplace->setChecked(spec.torrent.replaceTrackers);
    impl_->torrentRefresh->setValue(spec.torrent.trackerRefreshMinutes);
    impl_->torrentSeedRatio->setValue(static_cast<double>(spec.torrent.seedRatioPermille) / 1000);
    impl_->torrentSeedSeconds->setValue(static_cast<int>(spec.torrent.seedSeconds));
    QStringList headers;
    for (const auto& [name, value] : spec.headers)
        headers << QString::fromStdString(name + ": " + value);
    impl_->headers->setPlainText(headers.join('\n'));
    impl_->media->setChecked(spec.kind == TransferKind::Media);
    impl_->liveFormat->setCurrentIndex((spec.url.starts_with("rtsp://") || spec.url.starts_with("rtsps://"))
                                           ? 4
                                       : (spec.url.starts_with("rtmp://") || spec.url.starts_with("rtmps://"))
                                           ? 3
                                           : static_cast<int>(spec.live.format));
    impl_->liveDuration->setValue(spec.live.durationSeconds);
    impl_->liveSize->setValue(static_cast<int>((spec.live.maxBytes + 1048575) / 1048576));
    impl_->exactLiveBytes = spec.live.maxBytes;
    impl_->live->setChecked(spec.kind == TransferKind::Live);
    if (!spec.mediaDownloader.empty())
        impl_->downloader->setText(QString::fromStdU16String(spec.mediaDownloader.u16string()));
    if (!spec.mediaMuxer.empty())
        impl_->muxer->setText(QString::fromStdU16String(spec.mediaMuxer.u16string()));
    impl_->destination->setText(QString::fromStdU16String(spec.destination.u16string()));
    impl_->originAuthenticationRequired->setChecked(requiresOriginAuthentication(spec));
    impl_->originAuthenticationRequired->setEnabled(!isTorrentUrl(spec.url) && !isSftpUrl(spec.url) &&
                                                    !hasOriginMaterial(spec));
    impl_->sftpHostKey->setText(QString::fromStdString(spec.sftp.hostKeySha256));
    impl_->sftpUsername->setText(QString::fromUtf8(spec.sftp.username));
    impl_->sftpAuthentication->setCurrentIndex(static_cast<int>(spec.sftp.authentication));
    impl_->sftpPassword->setText(QString::fromUtf8(spec.sftp.password));
    impl_->sftpPrivateKey->setText(QString::fromStdU16String(spec.sftp.privateKeyFile.u16string()));
    impl_->sftpKeyPassphrase->setText(QString::fromUtf8(spec.sftp.keyPassphrase));
    impl_->updateStorage();
    impl_->selection->setSelection(spec.mediaSelection, spec.audioOnly, spec.mediaFormat);
    impl_->origins->readFrom(spec);
    impl_->httpMethod->setCurrentIndex(spec.httpRequest.method == HttpMethod::Post ? 1 : 0);
    impl_->postContentType->setCurrentText(QString::fromStdString(spec.httpRequest.contentType));
    impl_->postBody->setPlainText(QString::fromUtf8(spec.httpRequest.body));
    impl_->postConfirmed->setChecked(spec.httpRequest.bodyProvided);
}
bool AddDownloadDialog::rememberProxyCredentials() const { return impl_->rememberProxy->isChecked(); }
void AddDownloadDialog::setStoredProxyCredentials(bool stored) {
    impl_->storedProxy = stored;
    impl_->storedProxyEndpoint = impl_->proxy->text().trimmed();
    impl_->rememberProxy->setChecked(stored);
    impl_->updateStorage();
}
void AddDownloadDialog::setQueues(const std::vector<DownloadQueue>& queues, std::string selected,
                                  bool editable) {
    const QSignalBlocker block(impl_->queue);
    impl_->queue->clear();
    const auto t = [this](const char* en, const char* zh) {
        return QString::fromUtf8(impl_->chinese ? zh : en);
    };
    for (const auto& value : queues) {
        auto name = value.id == defaultQueueId && value.name == "Default"
                        ? t("Default", "默认队列")
                        : QString::fromStdString(value.name);
        if (!value.enabled)
            name += t(" (paused)", "（已暂停）");
        impl_->queue->addItem(name, QString::fromStdString(value.id));
    }
    if (queues.empty())
        impl_->queue->addItem(t("Default", "默认队列"), defaultQueueId);
    auto index = impl_->queue->findData(QString::fromStdString(selected));
    if (index < 0 && !editable) {
        impl_->queue->addItem(t("Unavailable queue", "队列不可用"), QString::fromStdString(selected));
        index = impl_->queue->count() - 1;
    }
    impl_->queue->setCurrentIndex(index >= 0 ? index : 0);
    impl_->queue->setEnabled(editable);
    if (!editable)
        impl_->queue->setToolTip(t("Use Move to queue from the task menu after pausing.",
                                   "暂停任务后，可通过右键菜单移动到其他队列。"));
}
std::string AddDownloadDialog::queueId() const {
    return impl_->queue->currentData().toString().toStdString();
}
void AddDownloadDialog::setMediaInspector(MediaInspectionFunction function, std::string taskId) {
    impl_->mediaTaskId = std::move(taskId);
    impl_->selection->setInspector(std::move(function));
}
} // namespace maskpilot
