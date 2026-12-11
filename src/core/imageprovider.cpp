#include "imageprovider.hpp"

#include <qcontainerfwd.h>
#include <qdatetime.h>
#include <qdebug.h>
#include <qfileinfo.h>
#include <qimage.h>
#include <qimagereader.h>
#include <qlist.h>
#include <qlogging.h>
#include <qmap.h>
#include <qminmax.h>
#include <qmutex.h>
#include <qnamespace.h>
#include <qobject.h>
#include <qpixmap.h>
#include <qqmlengine.h>
#include <qsize.h>
#include <qtypes.h>
#include <qurl.h>

namespace {

namespace {
QMap<QString, QsImageHandle*> liveImages; // NOLINT
quint32 handleIndex = 0;                  // NOLINT
} // namespace

void parseReq(const QString& req, QString& target, QString& param) {
	auto splitIdx = req.indexOf('/');
	if (splitIdx != -1) {
		target = req.sliced(0, splitIdx);
		param = req.sliced(splitIdx + 1);
	} else {
		target = req;
	}
}

} // namespace

QSize constrainedImageSize(QSize size, const QSize& requestedSize) {
	if (size.isEmpty()) return size;
	auto bounds = size;
	if (requestedSize.width() > 0) bounds.setWidth(qMin(size.width(), requestedSize.width()));
	if (requestedSize.height() > 0) bounds.setHeight(qMin(size.height(), requestedSize.height()));
	return size.scaled(bounds, Qt::KeepAspectRatio);
}

QsImageHandle::QsImageHandle(QQmlImageProviderBase::ImageType type)
    : type(type)
    , id(QString::number(++handleIndex)) {
	liveImages.insert(this->id, this);
}

QsImageHandle::~QsImageHandle() { liveImages.remove(this->id); }

QString QsImageHandle::url() const {
	QString url = "image://";
	if (this->type == QQmlImageProviderBase::Image) url += "qsimage";
	else if (this->type == QQmlImageProviderBase::Pixmap) url += "qspixmap";
	url += "/" + this->id;
	return url;
}

QImage
QsImageHandle::requestImage(const QString& /*unused*/, QSize* /*unused*/, const QSize& /*unused*/) {
	qWarning() << "Image handle" << this << "does not provide QImages";
	return QImage();
}

QPixmap QsImageHandle::
    requestPixmap(const QString& /*unused*/, QSize* /*unused*/, const QSize& /*unused*/) {
	qWarning() << "Image handle" << this << "does not provide QPixmaps";
	return QPixmap();
}

QImage QsImageProvider::requestImage(const QString& id, QSize* size, const QSize& requestedSize) {
	QString target;
	QString param;
	parseReq(id, target, param);

	auto* handle = liveImages.value(target);
	if (handle != nullptr) {
		return handle->requestImage(param, size, requestedSize);
	} else {
		qWarning() << "Requested image from unknown handle" << id;
		return QImage();
	}
}

QPixmap
QsPixmapProvider::requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) {
	QString target;
	QString param;
	parseReq(id, target, param);

	auto* handle = liveImages.value(target);
	if (handle != nullptr) {
		return handle->requestPixmap(param, size, requestedSize);
	} else {
		qWarning() << "Requested image from unknown handle" << id;
		return QPixmap();
	}
}

QString QsIndexedImageHandle::url() const {
	return this->QsImageHandle::url() % '/' % QString::number(this->changeIndex);
}

void QsIndexedImageHandle::imageChanged() { ++this->changeIndex; }

namespace {

struct CachedFileEntry {
	QString path;
	qint64 mtimeMs = 0;
	QSize requestedSize;
	QImage image;
};

QMutex cachedFileMutex;           // NOLINT
QList<CachedFileEntry> fileCache; // NOLINT
constexpr qsizetype MAX_CACHED_FILES = 4;

} // namespace

QImage QsCachedFileImageProvider::requestImage(
    const QString& id,
    QSize* size,
    const QSize& requestedSize
) {
	const auto decoded = QUrl::fromPercentEncoding(id.toUtf8());
	const QUrl url(decoded);
	const auto path = url.isLocalFile() ? url.toLocalFile() : decoded;
	const QFileInfo info(path);
	if (!info.isFile()) return QImage();

	const auto mtimeMs = info.lastModified().toMSecsSinceEpoch();

	{
		const QMutexLocker lock(&cachedFileMutex);
		for (qsizetype i = fileCache.size() - 1; i >= 0; --i) {
			const auto& entry = fileCache[i];
			if (entry.path == path && entry.mtimeMs == mtimeMs
			    && entry.requestedSize == requestedSize)
			{
				const auto img = entry.image;
				fileCache.move(i, fileCache.size() - 1);
				if (size != nullptr) *size = img.size();
				return img;
			}
		}
	}

	QImageReader reader(path);
	reader.setAutoTransform(true);
	if ((requestedSize.width() > 0 || requestedSize.height() > 0) && reader.size().isValid()) {
		const auto target = constrainedImageSize(reader.size(), requestedSize);
		if (!target.isEmpty()) reader.setScaledSize(target);
	}

	const auto img = reader.read();
	if (img.isNull()) {
		qWarning() << "Failed to load cached image" << path << reader.errorString();
		return img;
	}

	if (size != nullptr) *size = img.size();

	{
		const QMutexLocker lock(&cachedFileMutex);
		for (qsizetype i = fileCache.size() - 1; i >= 0; --i) {
			if (fileCache[i].path == path && fileCache[i].requestedSize == requestedSize) {
				fileCache.removeAt(i);
			}
		}
		fileCache.append(CachedFileEntry {path, mtimeMs, requestedSize, img});
		if (fileCache.size() > MAX_CACHED_FILES) {
			fileCache.removeFirst();
		}
	}

	return img;
}
