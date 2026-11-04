//##########################################################################
//#  Leica Cloud Mapper - the licence dongle: see LcmLicence.h             #
//##########################################################################

#include "LcmLicence.h"

#include "DongleGuard.h"
#include "DongleGuardConfig.h"

#include <QApplication>
#include <QDateTime>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariant>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <SetupAPI.h>
#include <bcrypt.h>
#include <cfgmgr32.h>

#pragma comment( lib, "setupapi.lib" )
#pragma comment( lib, "cfgmgr32.lib" )

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace LcmLicence
{
namespace
{
	// (set on the application object: the plugins have their own copy of this code, the flags are shared)
	const char* kOkProperty      = "lcmLicenceOk";
	const char* kWatchedProperty = "lcmLicenceWatched";

	// the dongle as Windows lists it: Feitian's ROCKEY4ND
	const wchar_t* kDongleId = L"VID_096E&PID_0006";

	// Rockey4ND_X64.dll as Feitian signs it (SHA-256): another file in its place - one that answers "the dongle is
	// there" without one - is not loaded. A new version from Feitian needs its hash here
	const uint8_t kRockeySha256[32] = { 0xFD, 0xCD, 0x2E, 0x8B, 0x99, 0x7E, 0x99, 0x16, 0x4A, 0x9D, 0x7D, 0xF3, 0xB1, 0xF5, 0x28, 0x16,
	                                    0xF1, 0xC8, 0xE5, 0x43, 0x8E, 0x5A, 0x92, 0x1E, 0x04, 0xB8, 0x79, 0xEB, 0x25, 0x47, 0x1E, 0x41 };

	// the HID device interface class (GUID_DEVINTERFACE_HID, hidclass.h)
	const GUID kHidInterface = { 0x4D1E55B2, 0xF16F, 0x11CF, { 0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 } };

	HANDLE s_wake = nullptr; //!< set when Windows says a HID device went
	bool   s_commandLine = false; //!< started on the command line (no window to lock)
	DWORD  s_watchThread = 0;     //!< the watch thread (its "locked" box is not locked)

	// the program's windows locked while the dongle is away
	std::mutex        s_lockMutex;
	std::vector<HWND> s_lockedWindows;
	std::atomic<bool> s_locking{ false };

	bool sha256Of( HANDLE file, uint8_t out[32] )
	{
		BCRYPT_ALG_HANDLE  alg  = nullptr;
		BCRYPT_HASH_HANDLE hash = nullptr;
		bool ok = BCRYPT_SUCCESS( BCryptOpenAlgorithmProvider( &alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0 ) )
		          && BCRYPT_SUCCESS( BCryptCreateHash( alg, &hash, nullptr, 0, nullptr, 0, 0 ) );
		static uint8_t buffer[1 << 16];
		while ( ok )
		{
			DWORD n = 0;
			if ( !ReadFile( file, buffer, sizeof( buffer ), &n, nullptr ) ) ok = false;
			else if ( n == 0 ) break;
			else ok = BCRYPT_SUCCESS( BCryptHashData( hash, buffer, n, 0 ) );
		}
		ok = ok && BCRYPT_SUCCESS( BCryptFinishHash( hash, out, 32, 0 ) );
		if ( hash ) BCryptDestroyHash( hash );
		if ( alg ) BCryptCloseAlgorithmProvider( alg, 0 );
		return ok;
	}

	//! Feitian's library from the program's folder, only when it is the file Feitian signed
	DongleGuard::RockeyFn pinnedRockey()
	{
		static DongleGuard::RockeyFn cached = nullptr;
		if ( cached ) return cached;
		wchar_t path[MAX_PATH * 2];
		const DWORD n = GetModuleFileNameW( nullptr, path, static_cast<DWORD>( std::size( path ) ) );
		if ( n == 0 || n >= std::size( path ) ) return nullptr;
		wchar_t* slash = wcsrchr( path, L'\\' );
		if ( !slash ) return nullptr;
		wcscpy_s( slash + 1, std::size( path ) - ( slash + 1 - path ), L"Rockey4ND_X64.dll" );
		// (open, read-only for everyone, while it is checked and loaded: not swapped in between)
		HANDLE file = CreateFileW( path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr );
		if ( file == INVALID_HANDLE_VALUE ) return nullptr;
		uint8_t hash[32];
		if ( sha256Of( file, hash ) && std::memcmp( hash, kRockeySha256, 32 ) == 0 )
		{
			if ( HMODULE lib = LoadLibraryExW( path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH ) )
				cached = reinterpret_cast<DongleGuard::RockeyFn>( GetProcAddress( lib, "Rockey" ) );
		}
		CloseHandle( file );
		return cached;
	}

	DongleGuard::Result runCheck()
	{
		DongleGuard::RockeyFn rockey = pinnedRockey();
		if ( !rockey )
		{
			DongleGuard::Result r;
			r.status = DongleGuard::Status::LibraryMissing;
			return r;
		}
		return DongleGuard::CheckDongles( DongleGuardConfig::Keys(), DongleGuardConfig::Passwords(), DongleGuardConfig::kProductCode,
		                                  static_cast<int64_t>( std::time( nullptr ) ), rockey );
	}

	//! A ROCKEY4ND in the list of devices plugged in now (cannot tell: true - the minute's check decides)
	bool donglePresent()
	{
		HDEVINFO devices = SetupDiGetClassDevsW( nullptr, L"HID", nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES );
		if ( devices == INVALID_HANDLE_VALUE ) return true;
		bool found = false;
		SP_DEVINFO_DATA device = {};
		device.cbSize = sizeof( device );
		wchar_t id[512];
		for ( DWORD i = 0; !found && SetupDiEnumDeviceInfo( devices, i, &device ); ++i )
		{
			if ( !SetupDiGetDeviceInstanceIdW( devices, &device, id, static_cast<DWORD>( std::size( id ) ), nullptr ) ) continue;
			_wcsupr_s( id );
			found = wcsstr( id, kDongleId ) != nullptr;
		}
		SetupDiDestroyDeviceInfoList( devices );
		return found;
	}

	//! Ends the program now, and leaves a note for its next start (why it closed)
	[[noreturn]] void stop( const char* why )
	{
		{
			QSettings settings;
			settings.setValue( "licence/stopped", QStringLiteral( "%1|%2" ).arg( QDateTime::currentDateTime().toString( Qt::ISODate ), QString::fromLatin1( why ) ) );
			settings.sync();
		}
		TerminateProcess( GetCurrentProcess(), 3 );
		for ( ;; ) Sleep( INFINITE );
	}

	//! The note stop() left, in words (and taken away); none: empty
	QString takeStopNote()
	{
		QSettings settings;
		const QStringList note = settings.value( "licence/stopped" ).toString().split( '|' );
		settings.remove( "licence/stopped" );
		if ( note.size() < 2 ) return QString();
		const QString at = QDateTime::fromString( note[0], Qt::ISODate ).toString( "HH:mm 'on' d MMM" );
		return note[1] == QLatin1String( "unplugged" )
		           ? QStringLiteral( "Leica Cloud Mapper was closed at %1 because the licence dongle was unplugged." ).arg( at )
		           : QStringLiteral( "Leica Cloud Mapper was closed at %1 because the licence in the dongle could no longer be read." ).arg( at );
	}

	DWORD CALLBACK onDevice( HCMNOTIFICATION, PVOID, CM_NOTIFY_ACTION action, PCM_NOTIFY_EVENT_DATA, DWORD )
	{
		if ( action == CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL && s_wake ) SetEvent( s_wake );
		return ERROR_SUCCESS;
	}

	BOOL CALLBACK lockWindow( HWND window, LPARAM )
	{
		DWORD process = 0;
		const DWORD thread = GetWindowThreadProcessId( window, &process );
		if ( process != GetCurrentProcessId() || thread == s_watchThread || !IsWindowVisible( window ) || !IsWindowEnabled( window ) ) return TRUE;
		EnableWindow( window, FALSE );
		std::lock_guard<std::mutex> hold( s_lockMutex );
		s_lockedWindows.push_back( window );
		return TRUE;
	}

	//! Every window of the program greyed out, again every 0.3 s while locked (a window a running job opens, or one
	//! Qt enables again). A thread of its own: EnableWindow waits while a long job holds the windows' thread
	void lockerLoop()
	{
		while ( s_locking )
		{
			EnumWindows( lockWindow, 0 );
			Sleep( 300 );
		}
	}

	//! The dongle gone, or its licence no longer good (the user's friend's DongleGuard way, chosen by the user on 4 Nov):
	//! every window locked and a "SOFTWARE LOCKED" box on top - plugged back in + Retry: unlocked, the work still
	//! there; Cancel: the program closes. On the command line (no window): it closes at once
	void lockUntilBack( DongleGuard::Status status )
	{
		if ( s_commandLine ) stop( status == DongleGuard::Status::NoDongle ? "unplugged" : "licence" );
		s_locking = true;
		std::thread locker( lockerLoop );
		for ( ;; )
		{
			const std::wstring text =
			    L"SOFTWARE LOCKED - the licence dongle was removed or could not be verified while Leica Cloud Mapper was running.\n\n"
			    + QString::fromUtf8( DongleGuard::Describe( status ) ).toStdWString()
			    + L"\n\nPlug the licence dongle back in and click Retry to unlock Leica Cloud Mapper (your work is still there), "
			      L"or click Cancel to close it (work not saved is lost).\n\n(Status: "
			    + QString::fromLatin1( DongleGuard::Name( status ) ).toStdWString() + L")";
			if ( MessageBoxW( nullptr, text.c_str(), L"Leica Cloud Mapper - licence dongle",
			                  MB_RETRYCANCEL | MB_ICONWARNING | MB_SYSTEMMODAL | MB_TOPMOST | MB_SETFOREGROUND ) != IDRETRY )
				stop( donglePresent() ? "licence" : "unplugged" );
			status = runCheck().status;
			if ( status == DongleGuard::Status::Valid ) break;
		}
		// unlocked: the windows this locked enabled again
		s_locking = false;
		locker.join();
		std::vector<HWND> locked;
		{
			std::lock_guard<std::mutex> hold( s_lockMutex );
			locked.swap( s_lockedWindows );
		}
		for ( HWND window : locked )
			if ( IsWindow( window ) ) EnableWindow( window, TRUE );
	}

	void watchLoop( bool lookEverySecond )
	{
		s_watchThread = GetCurrentThreadId();
		using Clock = std::chrono::steady_clock;
		const auto every = std::chrono::minutes( DongleGuardConfig::kRecheckMinutes );
		auto next = Clock::now() + every;
		for ( ;; )
		{
			const bool told = WaitForSingleObject( s_wake, 1000 ) == WAIT_OBJECT_0;
			if ( lookEverySecond )
			{
				// gone twice, a quarter of a second apart (not a blip); after Windows' message, looked at for a second
				for ( int k = 0; k < ( told ? 4 : 1 ); ++k )
				{
					if ( !donglePresent() )
					{
						Sleep( 250 );
						if ( !donglePresent() )
						{
							lockUntilBack( DongleGuard::Status::NoDongle );
							next = Clock::now() + every;
							break;
						}
					}
					else if ( told ) Sleep( 250 );
				}
			}
			if ( Clock::now() >= next )
			{
				// the whole licence (three tries: a read can fail while another program talks to the dongle)
				DongleGuard::Status status = runCheck().status;
				for ( int tries = 1; status != DongleGuard::Status::Valid && tries < 3; ++tries )
				{
					Sleep( 1500 );
					status = runCheck().status;
				}
				if ( status != DongleGuard::Status::Valid ) lockUntilBack( status );
				next = Clock::now() + every;
			}
		}
	}
}

bool CheckAtStartup( bool commandLine )
{
	s_commandLine = commandLine;
	if ( qApp && qApp->property( kOkProperty ).toBool() ) return true;
	const QString closed = takeStopNote();
	for ( ;; )
	{
		const DongleGuard::Result r = runCheck();
		if ( r.status == DongleGuard::Status::Valid )
		{
			if ( qApp ) qApp->setProperty( kOkProperty, true );
			if ( !closed.isEmpty() && !commandLine )
				QMessageBox::information( nullptr, QStringLiteral( "Leica Cloud Mapper" ), closed + QStringLiteral( "\n\nWork that was not saved before then is lost." ) );
			return true;
		}
		if ( commandLine )
		{
			std::fprintf( stderr, "Leica Cloud Mapper: licence dongle check failed: %s (%s)\n", DongleGuard::Describe( r.status ), DongleGuard::Name( r.status ) );
			return false;
		}
		QMessageBox box;
		box.setIcon( QMessageBox::Warning );
		box.setWindowTitle( QStringLiteral( "Leica Cloud Mapper - licence dongle" ) );
		box.setText( ( closed.isEmpty() ? QString() : closed + QStringLiteral( "\n\n" ) )
		             + QStringLiteral( "Leica Cloud Mapper needs its licence dongle.\n\n" ) + QString::fromUtf8( DongleGuard::Describe( r.status ) )
		             + QStringLiteral( "\n\nPlug the dongle in, then click Try again." ) );
		box.setInformativeText( QStringLiteral( "(code: %1)" ).arg( QString::fromLatin1( DongleGuard::Name( r.status ) ) ) );
		QPushButton* again = box.addButton( QStringLiteral( "Try again" ), QMessageBox::AcceptRole );
		box.addButton( QStringLiteral( "Exit" ), QMessageBox::RejectRole );
		box.setDefaultButton( again );
		box.exec();
		if ( box.clickedButton() != again ) return false;
	}
}

void Watch()
{
	if ( !qApp || qApp->property( kWatchedProperty ).toBool() ) return;
	qApp->setProperty( kWatchedProperty, true );
	s_wake = CreateEventW( nullptr, FALSE, FALSE, nullptr );
	// Windows' word the moment a HID device goes (the thread then looks for the dongle)
	CM_NOTIFY_FILTER filter = {};
	filter.cbSize                       = sizeof( filter );
	filter.FilterType                   = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
	filter.u.DeviceInterface.ClassGuid  = kHidInterface;
	HCMNOTIFICATION notification        = nullptr;
	CM_Register_Notification( &filter, nullptr, onDevice, &notification );
	// the look every second only when it finds the dongle now, while the licence is good (a PC that lists it some other
	// way is not closed for nothing: the minute's check still is)
	const bool lookEverySecond = donglePresent();
	std::thread( [lookEverySecond]() { watchLoop( lookEverySecond ); } ).detach();
}

bool ForPlugin()
{
	if ( !qApp ) return false;
	if ( !qApp->property( kOkProperty ).toBool() && !CheckAtStartup( false ) ) return false;
	Watch();
	return true;
}
}
