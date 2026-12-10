/*
 Copyright (c) 2015, The Cinder Project

 This code is intended to be used with the Cinder C++ library, http://libcinder.org

 Redistribution and use in source and binary forms, with or without modification, are permitted provided that
 the following conditions are met:

 * Redistributions of source code must retain the above copyright notice, this list of conditions and
	the following disclaimer.
 * Redistributions in binary form must reproduce the above copyright notice, this list of conditions and
	the following disclaimer in the documentation and/or other materials provided with the distribution.

 THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED
 WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
 PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
 TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 POSSIBILITY OF SUCH DAMAGE.
*/

#include "cinder/Signals.h"

using namespace std;

namespace cinder { namespace signals {

Connection::Connection()
	: mPriority( 0 )
{
}

Connection::Connection( const std::shared_ptr<detail::Disconnector> &disconnector, const std::shared_ptr<detail::SignalLinkBase> &link, int priority )
	: mDisconnector( disconnector ), mLink( link ), mPriority( priority )
{
}

Connection::Connection( const Connection &other )
	: mDisconnector( other.mDisconnector ), mLink( other.mLink ), mPriority( other.mPriority )
{
}

Connection::Connection( Connection &&other ) noexcept
	: mDisconnector( move( other.mDisconnector ) ), mLink( move( other.mLink ) ), mPriority( move( other.mPriority ) )
{
	other.mDisconnector.reset();
	other.mLink.reset();
}

Connection& Connection::operator=( const Connection &rhs )
{
	mDisconnector = rhs.mDisconnector;
	mLink = rhs.mLink;
	mPriority = rhs.mPriority;

	return *this;
}

Connection& Connection::operator=( Connection &&rhs ) noexcept
{
	mDisconnector = move( rhs.mDisconnector );
	mLink = move( rhs.mLink );
	mPriority = move( rhs.mPriority );

	rhs.mDisconnector.reset();
	rhs.mLink.reset();

	return *this;
}

bool Connection::disconnect()
{
	// Do not mutate mLink here: concurrent disconnect()/isConnected() on the same Connection object
	// (e.g. a self-disconnecting slot invoked by two simultaneous emissions) must remain data-race-free;
	// disconnector->disconnect() marks the link disconnected and releases Signal ownership under its mutex.
	auto disconnector = mDisconnector.lock();
	auto link = mLink.lock();
	if( disconnector && link ) {
		return disconnector->disconnect( link, mPriority );
	}

	return false;
}

bool Connection::isConnected() const
{
	auto disconnector = mDisconnector.lock();
	auto link = mLink.lock();
	if( ! disconnector || ! link )
		return false;
	lock_guard<recursive_mutex> lock( disconnector->getMutex() );
	return disconnector->isValid() && link->isConnected();
}

void Connection::disable()
{
	auto disconnector = mDisconnector.lock();
	auto link = mLink.lock();
	if( disconnector && link ) {
		lock_guard<recursive_mutex> lock( disconnector->getMutex() );
		if( disconnector->isValid() && link->isConnected() )
			link->disable();
	}
}

void Connection::enable()
{
	auto disconnector = mDisconnector.lock();
	auto link = mLink.lock();
	if( disconnector && link ) {
		lock_guard<recursive_mutex> lock( disconnector->getMutex() );
		if( disconnector->isValid() && link->isConnected() )
			link->enable();
	}
}

bool Connection::isEnabled() const
{
	auto disconnector = mDisconnector.lock();
	auto link = mLink.lock();
	if( disconnector && link ) {
		lock_guard<recursive_mutex> lock( disconnector->getMutex() );
		if( disconnector->isValid() && link->isConnected() )
			return link->isEnabled();
	}
	return false;
}

ScopedConnection::ScopedConnection()
{
}

ScopedConnection::~ScopedConnection()
{
	disconnect();
}

ScopedConnection::ScopedConnection( ScopedConnection &&other ) noexcept
	: Connection( std::move( other ) )
{
}

ScopedConnection::ScopedConnection( Connection &&other ) noexcept
	: Connection( std::move( other ) )
{
}

ScopedConnection& ScopedConnection::operator=( ScopedConnection &&rhs ) noexcept
{
	disconnect(); // first disconnect from existing
	Connection::operator=( std::move( rhs ) );
	return *this;
}

ConnectionList::~ConnectionList()
{
	clear();
}

void ConnectionList::add( Connection &&target )
{
	mConnections.emplace_back( std::move( target ) );
}

void ConnectionList::clear()
{
	for( auto &conn : mConnections )
		conn.disconnect();

	mConnections.clear();
}

namespace detail {

Disconnector::Disconnector( SignalBase *signal )
	: mSignal( signal )
{
}

bool Disconnector::disconnect( const std::shared_ptr<SignalLinkBase> &link, int priority )
{
	std::shared_ptr<void> detached;
	bool result = false;
	{
		lock_guard<recursive_mutex> lock( mMutex );
		if( ! mSignal )
			return false;
		result = mSignal->disconnect( link, priority, detached );
	}
	return result;
}

void Disconnector::invalidate()
{
	lock_guard<recursive_mutex> lock( mMutex );
	mSignal = nullptr;
}

} } } // namespace cinder::signals::detail
