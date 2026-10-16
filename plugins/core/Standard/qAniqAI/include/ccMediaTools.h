#pragma once

//##########################################################################
//#  Leica Cloud Mapper AI - pictures and videos made from a scan           #
//##########################################################################

#include <QImage>
#include <QString>

#include <memory>
#include <vector>

namespace MediaTools
{
	//! A plan picture: the points seen from straight above, black on white, the way the CloudMapper tutorial renders a
	//! building with its roof and ground cut off. Every point darkens its pixel, so walls (many points on top of each
	//! other) come out black and a floor seen thinly grey. 'xy' holds x, y pairs; the picture covers
	//! [x0, x0 + width * pixel) x [y0, y0 + height * pixel), north up.
	QImage PlanPicture( const std::vector<double>& xy, double x0, double y0, double pixel, int width, int height );

	//! An MP4 (H.264) with a silent sound track - a video with no sound track at all is turned into a GIF by chat apps
	//! such as Telegram - written with Windows' own Media Foundation (no other software needed). Each frame is scaled
	//! to the size given to open() (even numbers: H.264 needs them).
	class VideoWriter
	{
	public:
		VideoWriter();
		~VideoWriter();
		bool open( const QString& path, int width, int height, int fps, int bitrate, QString& error );
		bool add( const QImage& frame, QString& error );
		bool close( QString& error );
		bool isOpen() const;
		int  frames() const;

	private:
		struct Impl;
		std::unique_ptr<Impl> d;
	};
}
