//##########################################################################
//#  Leica Cloud Mapper AI - pictures and videos made from a scan           #
//##########################################################################

#include "ccMediaTools.h"

#include <QPainter>

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <codecapi.h>
#endif

namespace MediaTools
{

QImage PlanPicture( const std::vector<double>& xy, double x0, double y0, double pixel, int width, int height )
{
	QImage image( width, height, QImage::Format_Grayscale8 );
	if ( image.isNull() || pixel <= 0.0 )
	{
		return QImage();
	}
	// the points in each pixel
	std::vector<unsigned short> count( static_cast<size_t>( width ) * height, 0 );
	for ( size_t i = 0; i + 1 < xy.size(); i += 2 )
	{
		const int px = static_cast<int>( ( xy[i] - x0 ) / pixel );
		const int py = height - 1 - static_cast<int>( ( xy[i + 1] - y0 ) / pixel ); // north up
		if ( px < 0 || py < 0 || px >= width || py >= height ) continue;
		unsigned short& c = count[static_cast<size_t>( py ) * width + px];
		if ( c < 65535 ) ++c;
	}
	// white, each point taking away 70 % of what is left: one point dark grey, two nearly black
	unsigned char shade[8];
	for ( int c = 0; c < 8; ++c ) shade[c] = static_cast<unsigned char>( std::lround( 255.0 * std::pow( 0.3, c ) ) );
	for ( int y = 0; y < height; ++y )
	{
		uchar* line = image.scanLine( y );
		const unsigned short* row = &count[static_cast<size_t>( y ) * width];
		for ( int x = 0; x < width; ++x ) line[x] = shade[std::min<int>( 7, row[x] )];
	}
	return image;
}

#ifdef _WIN32

struct VideoWriter::Impl
{
	IMFSinkWriter* writer   = nullptr;
	DWORD          video    = 0;
	DWORD          audio    = 0;
	bool           com      = false;
	bool           mf       = false;
	int            width    = 0;
	int            height   = 0;
	int            fps      = 25;
	LONGLONG       duration = 0; // of a frame, 100 ns
	LONGLONG       time     = 0;
	int            frames   = 0;
	std::vector<BYTE> silence;   // one frame's worth of silent 48 kHz stereo sound

	void release()
	{
		if ( writer ) { writer->Release(); writer = nullptr; }
		if ( mf ) { MFShutdown(); mf = false; }
		if ( com ) { CoUninitialize(); com = false; }
	}
};

VideoWriter::VideoWriter() : d( new Impl ) {}
VideoWriter::~VideoWriter()
{
	if ( d->writer ) d->writer->Finalize();
	d->release();
}
bool VideoWriter::isOpen() const { return d->writer != nullptr; }
int  VideoWriter::frames() const { return d->frames; }

static QString hr( const char* what, HRESULT h )
{
	return QStringLiteral( "%1 failed (0x%2)" ).arg( what ).arg( static_cast<unsigned long>( h ), 8, 16, QChar( '0' ) );
}

bool VideoWriter::open( const QString& path, int width, int height, int fps, int bitrate, QString& error )
{
	d->release();
	d->width    = std::max( 16, width & ~1 );
	d->height   = std::max( 16, height & ~1 );
	d->fps      = std::max( 1, std::min( 60, fps ) );
	d->duration = 10000000LL / d->fps;
	d->time     = 0;
	d->frames   = 0;
	const HRESULT co = CoInitializeEx( nullptr, COINIT_APARTMENTTHREADED );
	d->com = SUCCEEDED( co ); // (RPC_E_CHANGED_MODE: the thread has COM already, in another mode - fine)
	HRESULT h = MFStartup( MF_VERSION );
	if ( FAILED( h ) ) { error = hr( "Starting Windows Media Foundation", h ); d->release(); return false; }
	d->mf = true;

	IMFAttributes* attrs = nullptr;
	MFCreateAttributes( &attrs, 2 );
	if ( attrs )
	{
		attrs->SetUINT32( MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE );
		attrs->SetGUID( MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4 );
	}
	const std::wstring file = path.toStdWString();
	h = MFCreateSinkWriterFromURL( file.c_str(), nullptr, attrs, &d->writer );
	if ( attrs ) attrs->Release();
	if ( FAILED( h ) ) { error = hr( "Creating the video file", h ); d->release(); return false; }

	auto videoType = [&]( const GUID& subtype, bool output ) -> IMFMediaType*
	{
		IMFMediaType* t = nullptr;
		if ( FAILED( MFCreateMediaType( &t ) ) ) return nullptr;
		t->SetGUID( MF_MT_MAJOR_TYPE, MFMediaType_Video );
		t->SetGUID( MF_MT_SUBTYPE, subtype );
		t->SetUINT32( MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive );
		MFSetAttributeSize( t, MF_MT_FRAME_SIZE, d->width, d->height );
		MFSetAttributeRatio( t, MF_MT_FRAME_RATE, d->fps, 1 );
		MFSetAttributeRatio( t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1 );
		if ( output )
		{
			t->SetUINT32( MF_MT_AVG_BITRATE, static_cast<UINT32>( std::max( 500000, bitrate ) ) );
			t->SetUINT32( MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Main );
		}
		else
		{
			t->SetUINT32( MF_MT_DEFAULT_STRIDE, static_cast<UINT32>( d->width * 4 ) ); // top-down rows, as a QImage
		}
		return t;
	};
	auto audioType = [&]( bool output ) -> IMFMediaType*
	{
		IMFMediaType* t = nullptr;
		if ( FAILED( MFCreateMediaType( &t ) ) ) return nullptr;
		t->SetGUID( MF_MT_MAJOR_TYPE, MFMediaType_Audio );
		t->SetGUID( MF_MT_SUBTYPE, output ? MFAudioFormat_AAC : MFAudioFormat_PCM );
		t->SetUINT32( MF_MT_AUDIO_BITS_PER_SAMPLE, 16 );
		t->SetUINT32( MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000 );
		t->SetUINT32( MF_MT_AUDIO_NUM_CHANNELS, 2 );
		if ( output )
		{
			t->SetUINT32( MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 12000 ); // 96 kbit/s
		}
		else
		{
			t->SetUINT32( MF_MT_AUDIO_BLOCK_ALIGNMENT, 4 );
			t->SetUINT32( MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 48000 * 4 );
		}
		return t;
	};
	IMFMediaType* vOut = videoType( MFVideoFormat_H264, true );
	IMFMediaType* vIn  = videoType( MFVideoFormat_RGB32, false );
	IMFMediaType* aOut = audioType( true );
	IMFMediaType* aIn  = audioType( false );
	h = ( vOut && vIn && aOut && aIn ) ? S_OK : E_OUTOFMEMORY;
	if ( SUCCEEDED( h ) ) h = d->writer->AddStream( vOut, &d->video );
	if ( SUCCEEDED( h ) ) h = d->writer->SetInputMediaType( d->video, vIn, nullptr );
	if ( FAILED( h ) ) error = hr( "Setting up the H.264 video", h );
	HRESULT ha = S_OK;
	if ( SUCCEEDED( h ) )
	{
		ha = d->writer->AddStream( aOut, &d->audio );
		if ( SUCCEEDED( ha ) ) ha = d->writer->SetInputMediaType( d->audio, aIn, nullptr );
		if ( FAILED( ha ) ) error = hr( "Setting up the sound track", ha );
	}
	for ( IMFMediaType* t : { vOut, vIn, aOut, aIn } ) if ( t ) t->Release();
	if ( SUCCEEDED( h ) && SUCCEEDED( ha ) ) h = d->writer->BeginWriting();
	if ( FAILED( h ) || FAILED( ha ) )
	{
		if ( error.isEmpty() ) error = hr( "Starting the video", h );
		d->release();
		return false;
	}
	d->silence.assign( static_cast<size_t>( 48000 / d->fps ) * 4, 0 );
	return true;
}

bool VideoWriter::add( const QImage& frame, QString& error )
{
	if ( !d->writer ) { error = QStringLiteral( "The video is not open." ); return false; }
	// the frame at the video's size, centred on black when its shape differs
	QImage img( d->width, d->height, QImage::Format_RGB32 );
	if ( frame.width() == d->width && frame.height() == d->height )
	{
		img = frame.convertToFormat( QImage::Format_RGB32 );
	}
	else
	{
		img.fill( Qt::black );
		const QImage scaled = frame.scaled( d->width, d->height, Qt::KeepAspectRatio, Qt::SmoothTransformation );
		QPainter painter( &img );
		painter.drawImage( ( d->width - scaled.width() ) / 2, ( d->height - scaled.height() ) / 2, scaled );
	}
	const DWORD bytes = static_cast<DWORD>( d->width ) * d->height * 4;
	IMFMediaBuffer* buffer = nullptr;
	HRESULT h = MFCreateMemoryBuffer( bytes, &buffer );
	if ( SUCCEEDED( h ) )
	{
		BYTE* data = nullptr;
		h = buffer->Lock( &data, nullptr, nullptr );
		if ( SUCCEEDED( h ) )
		{
			for ( int y = 0; y < d->height; ++y ) std::memcpy( data + static_cast<size_t>( y ) * d->width * 4, img.constScanLine( y ), static_cast<size_t>( d->width ) * 4 );
			buffer->Unlock();
			buffer->SetCurrentLength( bytes );
		}
	}
	IMFSample* sample = nullptr;
	if ( SUCCEEDED( h ) ) h = MFCreateSample( &sample );
	if ( SUCCEEDED( h ) ) h = sample->AddBuffer( buffer );
	if ( SUCCEEDED( h ) ) h = sample->SetSampleTime( d->time );
	if ( SUCCEEDED( h ) ) h = sample->SetSampleDuration( d->duration );
	if ( SUCCEEDED( h ) ) h = d->writer->WriteSample( d->video, sample );
	if ( sample ) sample->Release();
	if ( buffer ) buffer->Release();
	if ( FAILED( h ) ) { error = hr( "Writing a video frame", h ); return false; }

	// the frame's length of silence
	IMFMediaBuffer* sound = nullptr;
	IMFSample* soundSample = nullptr;
	h = MFCreateMemoryBuffer( static_cast<DWORD>( d->silence.size() ), &sound );
	if ( SUCCEEDED( h ) )
	{
		BYTE* data = nullptr;
		if ( SUCCEEDED( sound->Lock( &data, nullptr, nullptr ) ) )
		{
			std::memset( data, 0, d->silence.size() );
			sound->Unlock();
			sound->SetCurrentLength( static_cast<DWORD>( d->silence.size() ) );
		}
		h = MFCreateSample( &soundSample );
	}
	if ( SUCCEEDED( h ) ) h = soundSample->AddBuffer( sound );
	if ( SUCCEEDED( h ) ) h = soundSample->SetSampleTime( d->time );
	if ( SUCCEEDED( h ) ) h = soundSample->SetSampleDuration( d->duration );
	if ( SUCCEEDED( h ) ) h = d->writer->WriteSample( d->audio, soundSample );
	if ( soundSample ) soundSample->Release();
	if ( sound ) sound->Release();
	if ( FAILED( h ) ) { error = hr( "Writing the sound track", h ); return false; }

	d->time += d->duration;
	++d->frames;
	return true;
}

bool VideoWriter::close( QString& error )
{
	if ( !d->writer ) return true;
	const HRESULT h = d->writer->Finalize();
	d->release();
	if ( FAILED( h ) ) { error = hr( "Finishing the video", h ); return false; }
	return true;
}

#else

struct VideoWriter::Impl { int frames = 0; };
VideoWriter::VideoWriter() : d( new Impl ) {}
VideoWriter::~VideoWriter() = default;
bool VideoWriter::isOpen() const { return false; }
int  VideoWriter::frames() const { return 0; }
bool VideoWriter::open( const QString&, int, int, int, int, QString& error ) { error = QStringLiteral( "Videos are written on Windows only." ); return false; }
bool VideoWriter::add( const QImage&, QString& error ) { error = QStringLiteral( "Videos are written on Windows only." ); return false; }
bool VideoWriter::close( QString& ) { return true; }

#endif

} // namespace MediaTools
