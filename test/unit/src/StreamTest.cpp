#include "catch.hpp"
#include "cinder/Stream.h"
#include "cinder/Filesystem.h"

#if defined( CINDER_MSW )
	#include "cinder/msw/CinderMsw.h"
	#include <windows.h>
	#include <winioctl.h>
#endif

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <type_traits>

using namespace ci;

static_assert( sizeof( StreamOffset ) == 8, "StreamOffset must be 64-bit" );
static_assert( std::is_signed_v<StreamOffset>, "StreamOffset must be signed" );

namespace {

struct TempFileGuard {
	fs::path path;
	~TempFileGuard()
	{
		if( ! path.empty() ) {
			std::error_code ec;
			fs::remove( path, ec );
		}
	}
};

// Creates a sparse file with sentinel bytes written at offsets spanning 0, >2 GiB, 3 GiB, and >4 GiB.
// Returns false if the filesystem cannot create a sparse file safely.
bool createSparseTestFile( const fs::path &path, const std::vector<std::pair<StreamOffset, uint64_t>> &sentinels )
{
#if defined( CINDER_MSW )
	HANDLE hFile = ::CreateFileW( path.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
	if( hFile == INVALID_HANDLE_VALUE )
		return false;

	DWORD bytesReturned = 0;
	if( ! ::DeviceIoControl( hFile, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &bytesReturned, nullptr ) ) {
		::CloseHandle( hFile );
		return false;
	}

	for( const auto &[offset, value] : sentinels ) {
		LARGE_INTEGER li;
		li.QuadPart = offset;
		if( ! ::SetFilePointerEx( hFile, li, nullptr, FILE_BEGIN ) ) {
			::CloseHandle( hFile );
			return false;
		}
		DWORD written = 0;
		if( ! ::WriteFile( hFile, &value, sizeof( value ), &written, nullptr ) || written != sizeof( value ) ) {
			::CloseHandle( hFile );
			return false;
		}
	}

	::CloseHandle( hFile );
	return true;
#else
	FILE *f = std::fopen( path.string().c_str(), "wb" );
	if( ! f )
		return false;

	for( const auto &[offset, value] : sentinels ) {
		if( fseeko( f, static_cast<off_t>( offset ), SEEK_SET ) != 0 ) {
			std::fclose( f );
			return false;
		}
		if( std::fwrite( &value, sizeof( value ), 1, f ) != 1 ) {
			std::fclose( f );
			return false;
		}
	}

	std::fclose( f );
	return true;
#endif
}

class SyntheticLargeIStream : public IStreamCinder {
  public:
	explicit SyntheticLargeIStream( StreamOffset totalSize )
		: mSize( totalSize )
	{
	}

	StreamOffset tell() const override { return mPos; }
	StreamOffset size() const override { return mSize; }
	bool isEof() const override { return mPos >= mSize; }

	void seekAbsolute( StreamOffset absoluteOffset ) override
	{
		StreamOffset target = ( absoluteOffset < 0 ) ? ( mSize + absoluteOffset ) : absoluteOffset;
		if( target < 0 || target > mSize )
			throw StreamExc();
		mPos = target;
	}

	void seekRelative( StreamOffset relativeOffset ) override
	{
		seekAbsolute( mPos + relativeOffset );
	}

	size_t readDataAvailable( void *dest, size_t maxSize ) override
	{
		if( mPos >= mSize )
			return 0;
		const StreamOffset remaining = mSize - mPos;
		const size_t count = static_cast<size_t>( std::min<StreamOffset>( remaining, static_cast<StreamOffset>( maxSize ) ) );
		auto *out = static_cast<uint8_t*>( dest );
		for( size_t i = 0; i < count; ++i ) {
			out[i] = byteAt( mPos + static_cast<StreamOffset>( i ) );
		}
		mPos += static_cast<StreamOffset>( count );
		return count;
	}

	static uint8_t byteAt( StreamOffset offset )
	{
		return static_cast<uint8_t>( ( offset * 131 + 17 ) & 0xFF );
	}

  protected:
	void IORead( void *t, size_t size ) override
	{
		if( readDataAvailable( t, size ) != size )
			throw StreamExc();
	}

  private:
	StreamOffset mSize = 0;
	StreamOffset mPos = 0;
};

class SyntheticLargeOStream : public OStream {
  public:
	StreamOffset tell() const override { return mPos; }

	void seekAbsolute( StreamOffset absoluteOffset ) override
	{
		mPos = absoluteOffset;
	}

	void seekRelative( StreamOffset relativeOffset ) override
	{
		mPos += relativeOffset;
	}

	size_t getBytesWritten() const { return mBytesWritten; }

  protected:
	void IOWrite( const void * /*t*/, size_t size ) override
	{
		mPos += static_cast<StreamOffset>( size );
		mBytesWritten += size;
	}

  private:
	StreamOffset mPos = 0;
	size_t mBytesWritten = 0;
};

} // anonymous namespace

TEST_CASE( "Stream negative seekAbsolute and short buffered reads" )
{
	TempFileGuard guard;
	guard.path = fs::temp_directory_path() / "cinder_stream_unit_small.bin";

	{
		auto os = writeFileStream( guard.path, false );
		REQUIRE( os != nullptr );
		std::array<uint8_t, 100> data;
		for( size_t i = 0; i < data.size(); ++i )
			data[i] = static_cast<uint8_t>( i );
		os->writeData( data.data(), data.size() );
		REQUIRE( os->tell() == 100 );

		// Negative seekAbsolute on OStreamFile should seek backwards from EOF
		os->seekAbsolute( -4 );
		REQUIRE( os->tell() == 96 );
		const std::array<uint8_t, 4> tail = { 200, 201, 202, 203 };
		os->writeData( tail.data(), tail.size() );
		REQUIRE( os->tell() == 100 );
	}

	SECTION( "IStreamFile" )
	{
		auto is = loadFileStream( guard.path );
		REQUIRE( is != nullptr );
		REQUIRE( is->size() == 100 );

		// Negative seekAbsolute resolves relative to end of file
		is->seekAbsolute( -4 );
		REQUIRE( is->tell() == 96 );
		std::array<uint8_t, 4> tail{};
		is->readData( tail.data(), tail.size() );
		REQUIRE( tail == std::array<uint8_t, 4>{ 200, 201, 202, 203 } );

		is->seekAbsolute( -100 );
		REQUIRE( is->tell() == 0 );
		uint8_t first = 0xFF;
		is->read( &first );
		REQUIRE( first == 0 );

		// Short read at EOF returns actual byte count, not requested size
		is->seekAbsolute( 95 );
		std::array<uint8_t, 16> buf{};
		buf.fill( 0xAA );
		const size_t n = is->readDataAvailable( buf.data(), buf.size() );
		REQUIRE( n == 5 );
		REQUIRE( is->tell() == 100 );
		REQUIRE( buf[0] == 95 );
		REQUIRE( buf[1] == 200 );
		REQUIRE( buf[4] == 203 );

		// Exact read past EOF throws
		is->seekAbsolute( 95 );
		REQUIRE_THROWS_AS( is->readData( buf.data(), 16 ), StreamExc );
	}

	SECTION( "IoStreamFile" )
	{
		FILE *f = nullptr;
#if defined( CINDER_MSW )
		f = _wfopen( guard.path.wstring().c_str(), L"r+b" );
#else
		f = std::fopen( guard.path.string().c_str(), "r+b" );
#endif
		REQUIRE( f != nullptr );
		auto io = IoStreamFile::create( f, true );
		REQUIRE( io->size() == 100 );

		io->seekAbsolute( -4 );
		REQUIRE( io->tell() == 96 );
		std::array<uint8_t, 4> tail{};
		io->readData( tail.data(), tail.size() );
		REQUIRE( tail == std::array<uint8_t, 4>{ 200, 201, 202, 203 } );

		io->seekAbsolute( 95 );
		std::array<uint8_t, 16> buf{};
		const size_t n = io->readDataAvailable( buf.data(), buf.size() );
		REQUIRE( n == 5 );
		REQUIRE( io->tell() == 100 );

		io->seekAbsolute( 95 );
		REQUIRE_THROWS_AS( io->readData( buf.data(), 16 ), StreamExc );
	}
}

TEST_CASE( "Stream 64-bit file offsets beyond 2 GiB and 4 GiB" )
{
	TempFileGuard guard;
	guard.path = fs::temp_directory_path() / "cinder_stream_unit_sparse64.bin";

	constexpr StreamOffset kOffset0 = 0;
	constexpr StreamOffset kOffset2GiB = ( static_cast<StreamOffset>( 1 ) << 31 ) + 123;
	constexpr StreamOffset kOffset3GiB = ( static_cast<StreamOffset>( 3 ) << 30 ) + 456;
	constexpr StreamOffset kOffset4GiB = ( static_cast<StreamOffset>( 1 ) << 32 ) + 789;

	const std::vector<std::pair<StreamOffset, uint64_t>> sentinels = {
		{ kOffset0,    0x1122334455667788ULL },
		{ kOffset2GiB, 0x2233445566778899ULL },
		{ kOffset3GiB, 0x33445566778899AAULL },
		{ kOffset4GiB, 0x445566778899AABBULL },
	};

	if( ! createSparseTestFile( guard.path, sentinels ) ) {
		WARN( "Skipping 64-bit sparse file test (filesystem does not support sparse files)" );
		return;
	}

	const StreamOffset expectedSize = kOffset4GiB + static_cast<StreamOffset>( sizeof( uint64_t ) );

	SECTION( "IStreamFile" )
	{
		auto is = loadFileStream( guard.path );
		REQUIRE( is != nullptr );
		REQUIRE( is->size() == expectedSize );

		for( const auto &[offset, expectedVal] : sentinels ) {
			is->seekAbsolute( offset );
			REQUIRE( is->tell() == offset );
			uint64_t val = 0;
			is->readData( &val, sizeof( val ) );
			REQUIRE( val == expectedVal );
			REQUIRE( is->tell() == offset + static_cast<StreamOffset>( sizeof( uint64_t ) ) );
		}

		// Relative seek backward across 4 GiB and 2 GiB boundaries
		is->seekAbsolute( kOffset4GiB );
		is->seekRelative( kOffset2GiB - kOffset4GiB );
		REQUIRE( is->tell() == kOffset2GiB );
		uint64_t val = 0;
		is->readData( &val, sizeof( val ) );
		REQUIRE( val == 0x2233445566778899ULL );

		// Negative absolute seek from EOF beyond 4 GiB
		is->seekAbsolute( -static_cast<StreamOffset>( sizeof( uint64_t ) ) );
		REQUIRE( is->tell() == kOffset4GiB );
		val = 0;
		is->readData( &val, sizeof( val ) );
		REQUIRE( val == 0x445566778899AABBULL );
	}

	SECTION( "IoStreamFile" )
	{
		FILE *f = nullptr;
#if defined( CINDER_MSW )
		f = _wfopen( guard.path.wstring().c_str(), L"r+b" );
#else
		f = std::fopen( guard.path.string().c_str(), "r+b" );
#endif
		REQUIRE( f != nullptr );
		auto io = IoStreamFile::create( f, true );
		REQUIRE( io->size() == expectedSize );

		io->seekAbsolute( kOffset4GiB );
		REQUIRE( io->tell() == kOffset4GiB );
		uint64_t val = 0;
		io->readData( &val, sizeof( val ) );
		REQUIRE( val == 0x445566778899AABBULL );

		io->seekAbsolute( -static_cast<StreamOffset>( sizeof( uint64_t ) ) );
		REQUIRE( io->tell() == kOffset4GiB );
	}
}

TEST_CASE( "loadStreamBuffer and loadStreamMemory reject negative sizes" )
{
	auto negativeStream = std::make_shared<SyntheticLargeIStream>( -1 );
	REQUIRE_THROWS_AS( loadStreamBuffer( negativeStream ), StreamExc );

	std::shared_ptr<uint8_t> data;
	size_t dataSize = 0;
	REQUIRE_THROWS_AS( loadStreamMemory( negativeStream, &data, &dataSize ), StreamExc );
}

#if defined( CINDER_MSW )
TEST_CASE( "ComIStream and ComOStream 64-bit offsets" )
{
	constexpr StreamOffset k5GiB = static_cast<StreamOffset>( 5 ) << 30;
	constexpr StreamOffset k3GiB = static_cast<StreamOffset>( 3 ) << 30;
	constexpr StreamOffset k1GiB = static_cast<StreamOffset>( 1 ) << 30;

	SECTION( "ComIStream Seek, Stat, and Read across 4 GiB boundary" )
	{
		auto backing = std::make_shared<SyntheticLargeIStream>( k5GiB );
		msw::ComPtr<msw::ComIStream> comStream( new msw::ComIStream( backing ) );

		STATSTG st{};
		REQUIRE( comStream->Stat( &st, STATFLAG_NONAME ) == S_OK );
		REQUIRE( st.cbSize.QuadPart == static_cast<ULONGLONG>( k5GiB ) );

		// Seek to 3 GiB (would truncate to -1 GiB if cast to 32-bit off_t)
		LARGE_INTEGER move{};
		ULARGE_INTEGER newPos{};
		move.QuadPart = k3GiB;
		REQUIRE( comStream->Seek( move, STREAM_SEEK_SET, &newPos ) == S_OK );
		REQUIRE( newPos.QuadPart == static_cast<ULONGLONG>( k3GiB ) );
		REQUIRE( backing->tell() == k3GiB );

		// Read at 3 GiB
		std::array<uint8_t, 16> buf{};
		ULONG bytesRead = 0;
		REQUIRE( comStream->Read( buf.data(), static_cast<ULONG>( buf.size() ), &bytesRead ) == S_OK );
		REQUIRE( bytesRead == buf.size() );
		for( size_t i = 0; i < buf.size(); ++i )
			REQUIRE( buf[i] == SyntheticLargeIStream::byteAt( k3GiB + static_cast<StreamOffset>( i ) ) );

		// Seek with STREAM_SEEK_CUR past 4 GiB
		move.QuadPart = k1GiB;
		REQUIRE( comStream->Seek( move, STREAM_SEEK_CUR, &newPos ) == S_OK );
		REQUIRE( newPos.QuadPart == static_cast<ULONGLONG>( k3GiB + 16 + k1GiB ) );

		// Read when remaining is 4 GiB + 100 (regression test for 32-bit ULONG wraparound)
		const StreamOffset posWithOver4GiBLeft = k1GiB - 100;
		move.QuadPart = posWithOver4GiBLeft;
		REQUIRE( comStream->Seek( move, STREAM_SEEK_SET, &newPos ) == S_OK );
		REQUIRE( newPos.QuadPart == static_cast<ULONGLONG>( posWithOver4GiBLeft ) );

		std::array<uint8_t, 1024> bigBuf{};
		bytesRead = 0;
		REQUIRE( comStream->Read( bigBuf.data(), static_cast<ULONG>( bigBuf.size() ), &bytesRead ) == S_OK );
		REQUIRE( bytesRead == 1024 );

		// STREAM_SEEK_END with 0 and negative displacement
		move.QuadPart = 0;
		REQUIRE( comStream->Seek( move, STREAM_SEEK_END, &newPos ) == S_OK );
		REQUIRE( newPos.QuadPart == static_cast<ULONGLONG>( k5GiB ) );

		move.QuadPart = -32;
		REQUIRE( comStream->Seek( move, STREAM_SEEK_END, &newPos ) == S_OK );
		REQUIRE( newPos.QuadPart == static_cast<ULONGLONG>( k5GiB - 32 ) );

		// Short read at EOF returns S_FALSE
		bytesRead = 0;
		REQUIRE( comStream->Read( bigBuf.data(), 64, &bytesRead ) == S_FALSE );
		REQUIRE( bytesRead == 32 );

		// Optional output pointers may be null
		move.QuadPart = 0;
		REQUIRE( comStream->Seek( move, STREAM_SEEK_SET, nullptr ) == S_OK );
		REQUIRE( comStream->Read( buf.data(), 4, nullptr ) == S_OK );
	}

	SECTION( "ComOStream Seek beyond 2 GiB and 4 GiB" )
	{
		auto backing = std::make_shared<SyntheticLargeOStream>();
		msw::ComPtr<msw::ComOStream> comStream( new msw::ComOStream( backing ) );

		LARGE_INTEGER move{};
		ULARGE_INTEGER newPos{};
		move.QuadPart = k3GiB;
		REQUIRE( comStream->Seek( move, STREAM_SEEK_SET, &newPos ) == S_OK );
		REQUIRE( newPos.QuadPart == static_cast<ULONGLONG>( k3GiB ) );
		REQUIRE( backing->tell() == k3GiB );

		move.QuadPart = k3GiB;
		REQUIRE( comStream->Seek( move, STREAM_SEEK_CUR, &newPos ) == S_OK );
		REQUIRE( newPos.QuadPart == static_cast<ULONGLONG>( k3GiB * 2 ) );

		const uint8_t payload[4] = { 1, 2, 3, 4 };
		REQUIRE( comStream->Write( payload, 4, nullptr ) == S_OK );
		REQUIRE( backing->getBytesWritten() == 4 );

		move.QuadPart = 0;
		REQUIRE( comStream->Seek( move, STREAM_SEEK_SET, nullptr ) == S_OK );
	}
}
#endif
