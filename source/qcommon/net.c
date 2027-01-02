/*
Copyright (C) 1997-2001 Id Software, Inc.

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/

#include "qcommon.h"

#include "sys_net.h"
#include "tracy/TracyC.h"
#include "../steamshim/src/parent/parent.h"
#include "../steamshim/src/mod_steam.h"
#ifdef _WIN32
#include "../win32/winquake.h"
#else
#include <unistd.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#endif

#define	MAX_LOOPBACK	4

#if !defined SHUT_RDWR && defined SD_BOTH
#	define SHUT_RDWR SD_BOTH
#endif

#if ( defined ( __FreeBSD__ ) && ( __FreeBSD_version < 600020 ) || defined ( __APPLE__ ) )
#	define USE_TCP_NOSIGPIPE
#endif

#ifndef MSG_NOSIGNAL
#	define MSG_NOSIGNAL 0
#endif


typedef struct
{
	uint8_t data[MAX_MSGLEN];
	int datalen;
} loopmsg_t;

typedef struct
{
	bool open;
	loopmsg_t msgs[MAX_LOOPBACK];
	int get, send;
} loopback_t;

static loopback_t loopbacks[2];
static char errorstring[MAX_PRINTMSG];
static bool	net_initialized = false;

#define MAX_IPS 16
static int numIP;
static uint8_t localIP[MAX_IPS][4];

// per-socket receive staging: starts at SDR_RING_INITIAL and doubles until a datagram fits, up
// to SDR_RING_MAX. The shim hands us up to SDR_MAX_REQUESTED_PACKETS per connection per dispatch
// while a reader takes one packet at a time, so a backlog is normal.
#define SDR_RING_INITIAL	16384
#define SDR_RING_MAX		( 1 << 20 )

// every staged datagram is framed so message boundaries survive the shared buffer
struct sdr_frame_hdr_s {
	uint64_t steamid;	// peer SteamID
	uint32_t size;		// payload bytes following this header
};

// bytes staged and not yet handed to a reader
#define SDR_RING_USED( rb ) ( (rb) ? ( (rb)->end - (rb)->start ) : 0 )

// how long NET_Sleep may sleep with an SDR socket in the set but no way to select() on the shim
// pipe. the child polls its own connections on a 1ms loop, so there is nothing to gain below it.
#define NET_SDR_POLL_MSEC	2

/*
* NET_SDR_Reserve
*
* Makes room for need more bytes at the write offset. Frames are written and read linearly, so
* the cheap move is to reclaim the prefix the reader has already consumed; only when that is not
* enough does the buffer double. Returns false at the cap.
*/
static bool NET_SDR_Reserve( struct socket_ring_buffer_s **prb, size_t need )
{
	struct socket_ring_buffer_s *rb = *prb;
	size_t used = SDR_RING_USED( rb );
	size_t reserve;
	struct socket_ring_buffer_s *next;

	if( rb && rb->end + need <= rb->reserve )
		return true;

	// slide the unread bytes back to the front before asking for more memory
	if( rb && used + need <= rb->reserve ) {
		if( used )
			memmove( rb->buffer, rb->buffer + rb->start, used );
		rb->start = 0;
		rb->end = used;
		return true;
	}

	if( used + need > SDR_RING_MAX )
		return false;

	reserve = rb ? rb->reserve : SDR_RING_INITIAL;
	while( reserve < used + need )
		reserve *= 2;
	if( reserve > SDR_RING_MAX )
		reserve = SDR_RING_MAX;

	next = malloc( sizeof( struct socket_ring_buffer_s ) + reserve );
	if( !next )
		return false;
	next->reserve = reserve;
	next->start = 0;
	next->end = used;
	if( used )
		memcpy( next->buffer, rb->buffer + rb->start, used );

	free( rb );
	*prb = next;
	return true;
}

/*
* NET_SDR_StagePacket
*
* Frames every datagram carried by a shim receive event into the socket's receive buffer, so
* NET_GetPacket can hand them back one at a time with their boundaries intact.
*/
void NET_SDR_StagePacket( socket_t *socket, const struct recv_messages_evt_s *evt )
{
	size_t offset = 0;
	int count = evt->count;

	assert( socket && socket->type == SOCKET_SDR );

	// messageinfo[] is fixed size but the count crossed the shim pipe, so it is input
	if( count > SDR_MAX_REQUESTED_PACKETS )
		count = SDR_MAX_REQUESTED_PACKETS;

	for( int i = 0; i < count; i++ ) {
		size_t isz = (size_t)evt->messageinfo[i].count;
		struct socket_ring_buffer_s *rb;
		struct sdr_frame_hdr_s hdr;

		// the per message counts are input in the same way the packet count is, and they are
		// what walks offset through the payload. stop at the extent the event declares rather
		// than trusting them to add up to it
		if( evt->messageinfo[i].count < 0 || offset + isz > evt->total ) {
			Com_DPrintf( "SDR: truncated receive event, dropped %d of %d packets\n",
				count - i, count );
			break;
		}

		// offset always advances, even for a dropped message, or the rest of the
		// concatenated payload buffer would be misread
		if( isz > MAX_MSGLEN ) {
			Com_DPrintf( "SDR: dropped oversized packet (%zu bytes)\n", isz );
			offset += isz;
			continue;
		}
		if( !NET_SDR_Reserve( &socket->buffer, sizeof( hdr ) + isz ) ) {
			Com_DPrintf( "SDR: receive buffer full, dropped packet (%zu bytes)\n", isz );
			offset += isz;
			continue;
		}

		hdr.steamid = evt->steamID;
		hdr.size = (uint32_t)isz;

		// read back after the reserve: it can reallocate or slide the contents
		rb = socket->buffer;
		memcpy( rb->buffer + rb->end, &hdr, sizeof( hdr ) );
		memcpy( rb->buffer + rb->end + sizeof( hdr ), evt->buffer + offset, isz );
		rb->end += sizeof( hdr ) + isz;
		offset += isz;
	}
}

/*
=============================================================================
PRIVATE FUNCTIONS
=============================================================================
*/

/*
* GetLastErrorString
*/
static const char *GetLastErrorString( void )
{
	switch( Sys_NET_GetLastError() )
	{
	case NET_ERR_UNKNOWN:		return "Unknown error";
	case NET_ERR_NONE:			return "No error";

	case NET_ERR_CONNRESET:		return "Connection reset or refused";
	case NET_ERR_INPROGRESS:	return "Operation in progress";
	case NET_ERR_MSGSIZE:		return "Oversized packet";
	case NET_ERR_WOULDBLOCK:	return "Operation should have blocked";
	case NET_ERR_UNSUPPORTED:	return "Unsupported address or protocol";
	default:					return "Unsupported error code";
	}
}

/*
* GetLocalAddress
*/
static void GetLocalAddress( void )
{
	struct addrinfo hints, *hostInfo, *i;
	char hostname[256];
	char *p;
	int ip;

	if( gethostname( hostname, 256 ) == SOCKET_ERROR )
		return;

	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET; // AF_INET6 for IPv6
	//hints.ai_flags = AI_NUMERICHOST;
	if( getaddrinfo( hostname, NULL, &hints, &hostInfo ) != 0 ) {
		return;
	}
	if( !hostInfo ) {
		return;
	}
	
	Com_Printf( "Hostname: %s\n", hostname );

	numIP = 0;
	for( i = hostInfo; i; i = i->ai_next) {
		if( numIP >= MAX_IPS ) {
			break;
		}

		ip = ntohl( ((struct sockaddr_in *)i->ai_addr)->sin_addr.s_addr );
		p = (char *)&ip;

		localIP[numIP][0] = p[0];
		localIP[numIP][1] = p[1];
		localIP[numIP][2] = p[2];
		localIP[numIP][3] = p[3];
		Com_Printf( "IP: %i.%i.%i.%i\n", (ip >> 24) & 0xff, (ip >> 16) & 0xff, (ip >> 8) & 0xff, ip & 0xff );
		numIP++;
	}

	freeaddrinfo( hostInfo );
}

/*
* AddressToSockaddress
*/
static bool AddressToSockaddress( const netadr_t *address, struct sockaddr_storage *sadr )
{
	assert( address );
	assert( sadr );

	switch( address->type )
	{
	case NA_IP:
		{
			const netadr_ipv4_t *na4 = &address->address.ipv4;
			struct sockaddr_in *sadr_in = (struct sockaddr_in *)sadr;

			memset( sadr_in, 0, sizeof( *sadr_in ) );
			sadr_in->sin_family = AF_INET;
			sadr_in->sin_port = na4->port;
			sadr_in->sin_addr.s_addr = *(int *)&na4->ip;
			return true;
		}

	case NA_IP6:
		{
			const netadr_ipv6_t *na6 = &address->address.ipv6;
			struct sockaddr_in6 *sadr_in6 = (struct sockaddr_in6 *)sadr;

			memset( sadr_in6, 0, sizeof( *sadr_in6 ) );
			sadr_in6->sin6_family = AF_INET6;
			sadr_in6->sin6_port = na6->port;
			sadr_in6->sin6_scope_id = na6->scope_id;
			memcpy( &sadr_in6->sin6_addr, na6->ip, sizeof( sadr_in6->sin6_addr ) );
			return true;
		}

	default:
		NET_SetErrorString( "Unsupported address type" );
		return false;
	}
}

/*
* SockaddressToAddress
*/
static bool SockaddressToAddress( const struct sockaddr *s, netadr_t *address )
{
	assert( s );
	assert( address );

	switch( s->sa_family )
	{
	case AF_INET:
		{
			const struct sockaddr_in *sadr_in = (const struct sockaddr_in *)s;
			netadr_ipv4_t *na4 = &address->address.ipv4;

			address->type = NA_IP;
			*(int*)na4->ip = sadr_in->sin_addr.s_addr;
			na4->port = sadr_in->sin_port;
			return true;
		}

	case AF_INET6:
		{
			const struct sockaddr_in6 *sadr_in6 = (const struct sockaddr_in6 *)s;
			netadr_ipv6_t *na6 = &address->address.ipv6;

			address->type = NA_IP6;
			memcpy( na6->ip, &sadr_in6->sin6_addr, sizeof( na6->ip ) );
			na6->port = sadr_in6->sin6_port;
			na6->scope_id = sadr_in6->sin6_scope_id;
			return true;
		}

	default:
		NET_SetErrorString( "Unknown address family" );
		return false;
	}
}

/*
* BindSocket
*/
static bool BindSocket( socket_handle_t handle, const netadr_t *address )
{
	struct sockaddr_storage sockaddress;
	socklen_t addrlen;

	if( !AddressToSockaddress( address, &sockaddress ) )
		return false;

	addrlen = ( sockaddress.ss_family == AF_INET6 ? sizeof( struct sockaddr_in6 ) : sizeof( struct sockaddr_in ) );
	if( bind( handle, (struct sockaddr*)&sockaddress, addrlen ) == SOCKET_ERROR )
	{
		NET_SetErrorStringFromLastError( "bind" );
		return false;
	}

	return true;
}

/*
* OpenSocket
* 
* returns handle or INVALID_SOCKET for error
*/
static socket_handle_t OpenSocket( socket_type_t type, bool ipv6 )
{
	socket_handle_t handle;
	int protocol = ( ipv6 ? PF_INET6 : PF_INET );

	switch( type )
	{
	case SOCKET_UDP:
		handle = socket( protocol, SOCK_DGRAM, IPPROTO_UDP );
		if( handle == INVALID_SOCKET )
		{
			NET_SetErrorStringFromLastError( "socket" );
			return INVALID_SOCKET;
		}
		break;

#ifdef TCP_SUPPORT
	case SOCKET_TCP:
		handle = socket( protocol, SOCK_STREAM, IPPROTO_TCP );
		if( handle == INVALID_SOCKET )
		{
			NET_SetErrorStringFromLastError( "socket" );
			return INVALID_SOCKET;
		}
		else
		{
			struct linger ling;

			ling.l_onoff = 1;
			ling.l_linger = 5;		// 0 for abortive disconnect

			if( setsockopt( handle, SOL_SOCKET, SO_LINGER, (char *)&ling, sizeof( ling ) ) < 0 )
			{
				NET_SetErrorStringFromLastError( "socket" );
				return INVALID_SOCKET;
			}
		}
		break;
#endif

	default:
		NET_SetErrorString( "Unknown socket type" );
		return INVALID_SOCKET;
	}

	// Win32's API only defines the IPV6_V6ONLY option since Windows Vista, but fortunately
	// the default value is what we want on Win32 anyway (IPV6_V6ONLY = true)
#ifdef IPV6_V6ONLY
	if( ipv6 )
	{
		int ipv6_only = 1;
		setsockopt( handle, IPPROTO_IPV6, IPV6_V6ONLY, (const void*)&ipv6_only, sizeof( ipv6_only ) );
	}
#endif

	return handle;
}

/*
* NET_SocketMakeBroadcastCapable
*/
static bool NET_SocketMakeBroadcastCapable( socket_handle_t handle )
{
	int num = 1;

	if( setsockopt( handle, SOL_SOCKET, SO_BROADCAST, (char *)&num, sizeof( num ) ) == SOCKET_ERROR )
	{
		NET_SetErrorStringFromLastError( "setsockopt" );
		return false;
	}

	return true;
}

/*
* NET_SocketMakeNonBlocking
*/
static bool NET_SocketMakeNonBlocking( socket_handle_t handle )
{
	ioctl_param_t _true = 1;

	if( Sys_NET_SocketIoctl( handle, FIONBIO, &_true ) == SOCKET_ERROR )
	{
		NET_SetErrorStringFromLastError( "Sys_NET_SocketIoctl" );
		return false;
	}

	return true;
}

static int NET_SDR_GetPacket( const socket_t *socket, netadr_t *address, msg_t *message )
{
	assert( socket && socket->open && socket->type == SOCKET_SDR );

	STEAMSHIM_dispatch();

	// read after the dispatch above, never before: staging can reallocate the buffer
	struct socket_ring_buffer_s *rb = socket->buffer;
	struct sdr_frame_hdr_s hdr;

	if( SDR_RING_USED( rb ) < sizeof( hdr ) )
		return 0;
	memcpy( &hdr, rb->buffer + rb->start, sizeof( hdr ) );

	size_t sz = hdr.size;
	if( sz > message->maxsize )
		sz = message->maxsize;
	memcpy( message->data, rb->buffer + rb->start + sizeof( hdr ), sz );
	// consume the whole frame even when the payload was clamped
	rb->start += sizeof( hdr ) + hdr.size;

	message->cursize   = sz;
	message->readcount = 0;
	NET_InitAddress( address, NA_SDR );
	address->address.steamid = hdr.steamid;

	return 1;
}

/*
* NET_UDP_GetPacket
*/
static int NET_UDP_GetPacket( const socket_t *socket, netadr_t *address, msg_t *message )
{
	struct sockaddr_storage from;
	socklen_t fromlen;
	int ret;

	assert( socket && socket->open && socket->type == SOCKET_UDP );
	assert( address );
	assert( message );
	assert( message->data );
	assert( message->maxsize > 0 );

	fromlen = sizeof( from );
	ret = recvfrom( socket->handle, (char*)message->data, message->maxsize, 0, (struct sockaddr *)&from, &fromlen );
	if( ret == SOCKET_ERROR )
	{
		net_error_t err;

		NET_SetErrorStringFromLastError( "recvfrom" );

		err = Sys_NET_GetLastError();
		if( err == NET_ERR_WOULDBLOCK || err == NET_ERR_CONNRESET )  // would block
			return 0;

		return -1;
	}

	if( !SockaddressToAddress( (struct sockaddr*)&from, address ) )
		return -1;

	if( ret == (int)message->maxsize )
	{
		NET_SetErrorString( "Oversized packet" );
		return -1;
	}

	message->readcount = 0;
	message->cursize = ret;

	return 1;
}

static bool NET_SDR_SendPacket( const socket_t *socket, const void *data, size_t length, const netadr_t *address, int flags ) {
	assert( socket && socket->type == SOCKET_SDR );

	// a send can race a connection teardown, so these are checked rather than asserted. without
	// a failure return here Netchan_DropAllFragments is unreachable on SDR and a dead shim looks
	// like a silently lossless link
	if( !socket->open || !socket->steam_handle ) {
		NET_SetErrorString( "Connection closed" );
		return false;
	}
	// two ceilings apply and the pipe one is the lower: the child reads a parent packet into a
	// fixed STEAM_PACKED_RESERVE_SIZE buffer and bails out of its command loop entirely - not
	// just skipping the packet - for anything larger, so an oversized send would take the shim
	// down with it. its own SDR_MAX_MESSAGE_SIZE check is an assert, compiled out in release
	if( length > SDR_MAX_SENDABLE_MESSAGE_SIZE ) {
		NET_SetErrorString( "Oversized packet" );
		return false;
	}

	struct send_message_evt_s *req = (struct send_message_evt_s*)malloc(sizeof(struct send_message_evt_s) + length);
	if( !req ) {
		NET_SetErrorString( "Out of memory" );
		return false;
	}

	// one way by design: the child performs the send and answers with nothing, so this is an
	// event rather than an RPC - see EVT_P2P_SEND_MESSAGE in steamshim_types.h
	if(socket->server) {
		req->cmd = EVT_SRV_P2P_SEND_MESSAGE;
	} else {
		req->cmd = EVT_P2P_SEND_MESSAGE;
	}

	// k_nSteamNetworkingSend_Unreliable = 0, _NoNagle = 1, _NoDelay = 4, _Reliable = 8.
	// note NoDelay must stay off on the reliable path: it makes steam discard a message it
	// can't hand off immediately, which defeats the point of asking for reliability
	req->messageReliability = ( flags & NET_SEND_RELIABLE ) ? ( 8 | 1 ) : ( 0 | 4 | 1 );
	req->count = length;
	req->handle = socket->steam_handle;
	memcpy(req->buffer, data, length);
	int sent = STEAMSHIM_sendEVT(req, sizeof (struct send_message_evt_s) + length);
	free(req);

	if( sent != 0 ) {
		NET_SetErrorString( "Steam shim pipe write failed" );
		return false;
	}
	return true;
}

/*
* NET_UDP_SendPacket
*/
static bool NET_UDP_SendPacket( const socket_t *socket, const void *data, size_t length, const netadr_t *address )
{
	struct sockaddr_storage addr;
	socklen_t addrlen;

	assert( socket && socket->open && socket->type == SOCKET_UDP );
	assert( data );
	assert( address );
	assert( length > 0 );

	if( !AddressToSockaddress( address, &addr ) )
		return false;

	addrlen = ( addr.ss_family == AF_INET6 ? sizeof( struct sockaddr_in6 ) : sizeof( struct sockaddr_in ) );
	if( sendto( socket->handle, data, length, 0, (struct sockaddr *)&addr, addrlen ) == SOCKET_ERROR )
	{
		NET_SetErrorStringFromLastError( "sendto" );
		return false;
	}

	return true;
}

/*
* NET_IP_OpenSocket
*/
static bool NET_IP_OpenSocket( socket_t *sock, const netadr_t *address, socket_type_t socktype, bool server )
{
	int newsocket;
	const char *proto, *stype;

	assert( sock && !sock->open );
	assert( address );

	if( address->type == NA_IP )
		proto = "IP";
	else if( address->type == NA_IP6 )
		proto = "IPv6";
	else
	{
		NET_SetErrorString( "Invalid address type" );
		return false;
	}

	if( socktype == SOCKET_UDP )
		stype = "UDP";
#ifdef TCP_SUPPORT
	else if( socktype == SOCKET_TCP )
		stype = "TCP";
#endif
	else
	{
		NET_SetErrorString( "Invalid socket type" );
		return false;
	}

	if( NET_IsAnyAddress( address ) )
	{
		Com_Printf( "Opening %s/%s socket: *:%hu\n", stype, proto, NET_GetAddressPort( address ) );
	}
	else
	{
		Com_Printf( "Opening %s/%s socket: %s\n", stype, proto, NET_AddressToString( address ) );
	}

	if( ( newsocket = OpenSocket( socktype, ( address->type == NA_IP6 ? true : false ) ) ) == INVALID_SOCKET )
		return false;

	// make it non-blocking
	if( !NET_SocketMakeNonBlocking( newsocket ) )
	{
		Sys_NET_SocketClose( newsocket );
		return false;
	}

	if( socktype == SOCKET_UDP )
	{
		// make it broadcast capable
		if( !NET_SocketMakeBroadcastCapable( newsocket ) )
		{
			Sys_NET_SocketClose( newsocket );
			return false;
		}
	}

	// wsw : pb : make it reusable (fast release of port when quit)
	/*if( setsockopt(newsocket, SOL_SOCKET, SO_REUSEADDR, (char *)&i, sizeof(i)) == -1 ) {
	SetErrorStringFromErrno( "setsockopt" );
	return 0;
	}*/

	if( !BindSocket( newsocket, address ) )
	{
		Sys_NET_SocketClose( newsocket );
		return false;
	}

	sock->open = true;
	sock->type = socktype;
	sock->address = *address;
	sock->server = server;
	sock->handle = newsocket;

	return true;
}

/*
* NET_UDP_CloseSocket
*/
static void NET_UDP_CloseSocket( socket_t *socket )
{
	assert( socket && socket->type == SOCKET_UDP );

	if( !socket->open )
		return;

	Sys_NET_SocketClose( socket->handle );
	socket->handle = 0;
	socket->open = false;
}

static void NET_SDR_CloseSocket( socket_t *socket ) {
	// the ring is freed unconditionally: several paths (sv_oob.c, the ClosedByPeer transition in
	// cl_main.c) clear open on their own before we get here
	if( socket->open ) {
		struct p2p_disconnect_req_s req;
		req.cmd = socket->server ? RPC_SRV_P2P_DISCONNECT : RPC_P2P_DISCONNECT;
		req.handle = socket->steam_handle;
		STEAMSHIM_sendRPC( &req, sizeof req, NULL, NULL, NULL );
	}

	// this is the only place a receive ring is destroyed. it is idempotent - a second close
	// sees a NULL buffer and a zeroed handle - which SV_DropClient and the CS_ZOMBIE sweep
	// both rely on, since they can close the same client socket
	free( socket->buffer );
	socket->buffer = NULL;
	socket->open = false;
	socket->steam_handle = 0;
}

//=============================================================================

#ifdef TCP_SUPPORT
/*
* NET_TCP_Get
*/
static int NET_TCP_Get( const socket_t *socket, netadr_t *address, void *data, size_t length )
{
	int ret;

	assert( socket && socket->open && socket->type == SOCKET_TCP );
	assert( data );
	assert( length > 0 );

	ret = recv( socket->handle, data, length, 0 );
	if( ret == SOCKET_ERROR )
	{
		NET_SetErrorStringFromLastError( "recv" );
		if( Sys_NET_GetLastError() == NET_ERR_WOULDBLOCK )  // would block
			return 0;
		return -1;
	}

	if( address )
		*address = socket->remoteAddress;

	return ret;
}

/*
* NET_TCP_GetPacket
*/
static int NET_TCP_GetPacket( const socket_t *socket, netadr_t *address, msg_t *message )
{
	int ret;
	uint8_t buffer[MAX_PACKETLEN + 4];
	int len;

	assert( socket && socket->open && socket->connected && socket->type == SOCKET_TCP );
	assert( address );
	assert( message );

	// peek the message to see if the whole packet is ready
	ret = recv( socket->handle, (char*)buffer, sizeof( buffer ), MSG_PEEK );
	if( ret == SOCKET_ERROR )
	{
		NET_SetErrorStringFromLastError( "recv" );
		if( Sys_NET_GetLastError() == NET_ERR_WOULDBLOCK )  // would block
			return 0;
		return -1;
	}

	if( ret < 4 )  // the length information is not yet received
		return 0;

	memcpy( &len, buffer, 4 );
	len = LittleLong( len );

	if( len > MAX_PACKETLEN || len > (int)message->maxsize )
	{
		NET_SetErrorString( "Oversized packet" );
		return -1;
	}

	if( ret < len + 4 )  // the whole packet is not yet ready
		return 0;

	// ok we have the whole packet ready, get it

	// read the 4 byte header
	ret = NET_TCP_Get( socket, NULL, buffer, 4 );
	if( ret == -1 )
		return -1;
	if( ret != 4 )
	{
		NET_SetErrorString( "Couldn't read the whole packet" );
		return -1;
	}

	ret = NET_TCP_Get( socket, NULL, message->data, len );
	if( ret == SOCKET_ERROR )
		return -1;
	if( ret != (int)len )
	{
		NET_SetErrorString( "Couldn't read the whole packet" );
		return -1;
	}

	*address = socket->remoteAddress;

	message->readcount = 0;
	message->cursize = ret;

	return true;
}


/*
* NET_TCP_Send
*/
static int NET_TCP_Send( const socket_t *socket, const void *data, size_t length )
{
#ifdef USE_TCP_NOSIGPIPE
	int opt_val = 1;
#endif
	int ret;

	assert( socket && socket->open && socket->type == SOCKET_TCP );
	assert( data );
	assert( length > 0 );

#ifdef USE_TCP_NOSIGPIPE
	// Disable SIGPIPE
	// Currently ignore the return code from setsockopt
	setsockopt( socket->handle, SOL_SOCKET, SO_NOSIGPIPE, &opt_val, sizeof( opt_val ) );
#endif

	ret = send( socket->handle, data, length, MSG_NOSIGNAL );

#ifdef USE_TCP_NOSIGPIPE
	// Enable SIGPIPE
	opt_val = 0;
	setsockopt( socket->handle, SOL_SOCKET, SO_NOSIGPIPE, &opt_val, sizeof( opt_val ) );
#endif

	if( ret == SOCKET_ERROR )
	{
		NET_SetErrorStringFromLastError( "send" );
		if( Sys_NET_GetLastError() == NET_ERR_WOULDBLOCK )  // would block
			return 0;
		return -1;
	}

	return ret;
}

/*
* NET_TCP_Listen
*/
static bool NET_TCP_Listen( const socket_t *socket )
{
	assert( socket && socket->open && socket->type == SOCKET_TCP && socket->handle );

	if( listen( socket->handle, 8 ) == -1 )
	{
		NET_SetErrorStringFromLastError( "listen" );
		return false;
	}

	return true;
}

/*
* NET_TCP_Connect
*/
static connection_status_t NET_TCP_Connect( socket_t *socket, const netadr_t *address )
{
	struct sockaddr_storage sockaddress;
	socklen_t addrlen;

	assert( socket && socket->open && socket->type == SOCKET_TCP && socket->handle && !socket->connected );
	assert( address );

	if( !AddressToSockaddress( address, &sockaddress ) )
		return CONNECTION_FAILED;

	addrlen = ( sockaddress.ss_family == AF_INET6 ? sizeof( struct sockaddr_in6 ) : sizeof( struct sockaddr_in ) );
	if( connect( socket->handle, (struct sockaddr*)&sockaddress, addrlen ) == SOCKET_ERROR )
	{
		net_error_t err;

		err = Sys_NET_GetLastError();
		if( err == NET_ERR_INPROGRESS || err == NET_ERR_WOULDBLOCK )
		{
			socket->remoteAddress = *address;
			return CONNECTION_INPROGRESS;
		}
		else
		{
			NET_SetErrorStringFromLastError( "connect" );
			return CONNECTION_FAILED;
		}
	}

	socket->connected = true;
	socket->remoteAddress = *address;

	return CONNECTION_SUCCEEDED;
}

/*
* NET_TCP_CheckConnect
*/
static connection_status_t NET_TCP_CheckConnect( socket_t *socket )
{
	struct timeval timeout = { 0, 0 };
	int result;
	fd_set set;

	assert( socket && socket->open && socket->type == SOCKET_TCP );

	if( socket->connected )
		return CONNECTION_SUCCEEDED;

	FD_ZERO( &set );
	FD_SET( socket->handle, &set );

	if( ( result = select( socket->handle + 1, NULL, &set, NULL, &timeout ) ) == SOCKET_ERROR )
	{
		NET_SetErrorStringFromLastError( "select" );
		return CONNECTION_FAILED;
	}
	else if( result )
	{
		struct sockaddr_storage addr;
		socklen_t addr_size;

		if( !FD_ISSET( socket->handle, &set ) )
		{
			NET_SetErrorString( "Write fd not set" );
			return CONNECTION_FAILED;
		}

		// trick to check if we actually got connection succesfully
		// idea from http://cr.yp.to/docs/connect.html
		addr_size = sizeof( addr );
		if( getpeername( socket->handle, (struct sockaddr*)&addr, &addr_size ) != 0 )
		{
			char ch;
			recv( socket->handle, &ch, 1, 0 ); // produces right errno
			NET_SetErrorStringFromLastError( "getpeername" );
			return CONNECTION_FAILED;
		}

		socket->connected = true;

		return CONNECTION_SUCCEEDED;
	}
	else
	{
		return CONNECTION_INPROGRESS;
	}
}

/*
* NET_TCP_Accept
*/
static int NET_TCP_Accept( const socket_t *socket, socket_t *newsocket, netadr_t *address )
{
	struct sockaddr_storage sockaddress;
	socklen_t sockaddress_size;
	int handle;

	assert( socket && socket->open && socket->type == SOCKET_TCP && socket->handle );
	assert( newsocket );
	assert( address );

	sockaddress_size = sizeof( sockaddress );
	handle = accept( socket->handle, (struct sockaddr *)&sockaddress, &sockaddress_size );
	if( handle == SOCKET_ERROR )
	{
		if( Sys_NET_GetLastError() == NET_ERR_WOULDBLOCK )  // would block
			return 0;
		NET_SetErrorStringFromLastError( "accept" );
		return -1;
	}

	if( !SockaddressToAddress( (struct sockaddr *)&sockaddress, address ) )
		return -1;

	// make the new socket non-blocking
	if( !NET_SocketMakeNonBlocking( handle ) )
	{
		Sys_NET_SocketClose( handle );
		return -1;
	}

	newsocket->open = true;
	newsocket->type = SOCKET_TCP;
	newsocket->server = socket->server;
	newsocket->address = socket->address;
	newsocket->remoteAddress = *address;
	newsocket->handle = handle;

	return 1;
}

/*
* NET_TCP_CloseSocket
*/
static void NET_TCP_CloseSocket( socket_t *socket )
{
	assert( socket && socket->type == SOCKET_TCP );

	if( !socket->open )
		return;

	shutdown( socket->handle, SHUT_RDWR );

	Sys_NET_SocketClose( socket->handle );
	socket->handle = 0;
	socket->open = false;
	socket->connected = false;
}

/*
* NET_TCP_SetNodelay
*/
static int NET_TCP_SetNoDelay( socket_t *socket, int nodelay )
{
	assert( socket && socket->type == SOCKET_TCP );

	if( setsockopt( socket->handle, IPPROTO_TCP, TCP_NODELAY, (char *)&nodelay, sizeof( nodelay ) ) < 0 )
	{
		NET_SetErrorStringFromLastError( "socket" );
		return -1;
	}

	return 1;
}

#endif // TCP_SUPPORT

//===================================================================


/*
* NET_Loopback_GetPacket
*/
static int NET_Loopback_GetPacket( const socket_t *socket, netadr_t *address, msg_t *net_message )
{
	int i;
	loopback_t *loop;

	assert( socket->type == SOCKET_LOOPBACK && socket->open );

	loop = &loopbacks[socket->handle];

	if( loop->send - loop->get > ( MAX_LOOPBACK - 1 ) )  // wsw : jal (from q2pro)
		loop->get = loop->send - MAX_LOOPBACK + 1; // wsw : jal (from q2pro)
	// this is a known bug fix not subject to any copyright he literally added - 1 and + 1 to the original q2 source

	if( loop->get >= loop->send )
		return 0;

	i = loop->get & ( MAX_LOOPBACK-1 );
	loop->get++;

	memcpy( net_message->data, loop->msgs[i].data, loop->msgs[i].datalen );
	net_message->cursize = loop->msgs[i].datalen;
	memset( address, 0, sizeof( *address ) );
	address->type = NA_LOOPBACK;

	return 1;
}

/*
* NET_SendLoopbackPacket
*/
static bool NET_Loopback_SendPacket( const socket_t *socket, const void *data, size_t length,
										const netadr_t *address )
{
	int i;
	loopback_t *loop;

	assert( socket->open && socket->type == SOCKET_LOOPBACK );
	assert( data );
	assert( length > 0 );
	assert( address );

	if( address->type != NA_LOOPBACK )
	{
		NET_SetErrorString( "Invalid address" );
		return false;
	}

	loop = &loopbacks[socket->handle^1];

	i = loop->send & ( MAX_LOOPBACK - 1 );
	loop->send++;

	memcpy( loop->msgs[i].data, data, length );
	loop->msgs[i].datalen = length;

	return true;
}

/*
* NET_Loopback_OpenSocket
*/
static bool NET_Loopback_OpenSocket( socket_t *socket, const netadr_t *address, bool server )
{
	int i;

	assert( address );

	if( address->type != NA_LOOPBACK )
	{
		NET_SetErrorString( "Invalid address" );
		return false;
	}

	for( i = 0; i < 2; i++ )
	{
		if( !loopbacks[i].open )
			break;
	}
	if( i == 2 )
	{
		NET_SetErrorString( "Both loopback sockets already open" );
		return false;
	}

	memset( &loopbacks[i], 0, sizeof( loopbacks[i] ) );
	loopbacks[i].open = true;

	socket->open = true;
	socket->handle = i;

	socket->type = SOCKET_LOOPBACK;
	socket->address = *address;
	socket->server = server;

	return true;
}

/*
* NET_Loopback_CloseSocket
*/
static void NET_Loopback_CloseSocket( socket_t *socket )
{
	assert( socket->type == SOCKET_LOOPBACK );

	if( !socket->open )
		return;

	assert( socket->handle >= 0 && socket->handle < 2 );

	loopbacks[socket->handle].open = false;
	socket->open = false;
	socket->handle = 0;
}

#ifdef TCP_SUPPORT
/*
* NET_TCP_SendPacket
*/
static bool NET_TCP_SendPacket( const socket_t *socket, const void *data, size_t length )
{
	int len;

	assert( socket && socket->open && socket->type == SOCKET_TCP );
	assert( data );

	// we send the length of the packet first
	len = LittleLong( length );
	if( !NET_TCP_Send( socket, &len, 4 ) )
		return false;

	if( !NET_TCP_Send( socket, data, length ) )
		return false;

	return true;
}
#endif

/*
=============================================================================
PUBLIC FUNCTIONS
=============================================================================
*/

/*
* NET_GetPacket
* 
* 1	ok
* 0	not ready
* -1	error
*/
int NET_GetPacket( const socket_t *socket, netadr_t *address, msg_t *message )
{
	int ret;
	TracyCZoneN( ctx, "NET_GetPacket", 1 );
	assert( socket->open );

	if( !socket->open ) {
		TracyCZoneEnd( ctx );
		return -1;
	}

	switch( socket->type )
	{
	case SOCKET_LOOPBACK:
		ret = NET_Loopback_GetPacket( socket, address, message );
		break;

	case SOCKET_UDP:
		ret = NET_UDP_GetPacket( socket, address, message );
		break;

	case SOCKET_SDR:
		ret = NET_SDR_GetPacket( socket, address, message );
		break;

#ifdef TCP_SUPPORT
	case SOCKET_TCP:
		ret = NET_TCP_GetPacket( socket, address, message );
		break;
#endif

	default:
		assert( false );
		NET_SetErrorString( "Unknown socket type" );
		ret = -1;
		break;
	}

	TracyCZoneEnd( ctx );
	return ret;
}

/*
* NET_Get
* 
* 1	ok
* 0	no data ready
* -1	error
*/
int NET_Get( const socket_t *socket, netadr_t *address, void *data, size_t length )
{
	assert( socket->open );

	if( !socket->open )
		return -1;

	switch( socket->type )
	{
	case SOCKET_LOOPBACK:
	case SOCKET_UDP:
		NET_SetErrorString( "Operation not supported by the socket type" );
		return -1;

#ifdef TCP_SUPPORT
	case SOCKET_TCP:
		return NET_TCP_Get( socket, address, data, length );
#endif

	default:
		assert( false );
		NET_SetErrorString( "Unknown socket type" );
		return -1;
	}
}

/*
* NET_SendPacket
*/
bool NET_SendPacket( const socket_t *socket, const void *data, size_t length, const netadr_t *address, int flags )
{
	assert( socket->open );

	if( !socket->open )
		return false;

	if( address->type == NA_NOTRANSMIT )
		return true;

	// only SDR can act on the flags; the rest of the transports have a fixed delivery model
	switch( socket->type )
	{
	case SOCKET_LOOPBACK:
		return NET_Loopback_SendPacket( socket, data, length, address );

	case SOCKET_UDP:
		return NET_UDP_SendPacket( socket, data, length, address );
	case SOCKET_SDR:
		return NET_SDR_SendPacket( socket, data, length, address, flags );
#ifdef TCP_SUPPORT
	case SOCKET_TCP:
		return NET_TCP_SendPacket( socket, data, length );
#endif

	default:
		assert( false );
		NET_SetErrorString( "Unknown socket type" );
		return false;
	}
}

/*
* NET_Send
*/
int NET_Send( const socket_t *socket, const void *data, size_t length, const netadr_t *address )
{
	assert( socket->open );

	if( !socket->open )
		return -1;

	if( address->type == NA_NOTRANSMIT )
		return 0;

	switch( socket->type )
	{
	case SOCKET_LOOPBACK:
	case SOCKET_UDP:
		NET_SetErrorString( "Operation not supported by the socket type" );
		return -1;

#ifdef TCP_SUPPORT
	case SOCKET_TCP:
		return NET_TCP_Send( socket, data, length );
#endif

	default:
		assert( false );
		NET_SetErrorString( "Unknown socket type" );
		return -1;
	}
}

/*
* NET_AddressToString
*/
char *NET_AddressToString( const netadr_t *a )
{
	static char s[64];

	switch( a->type )
	{
	case NA_NOTRANSMIT:
		Q_strncpyz( s, "no-transmit", sizeof( s ) );
		break;
	case NA_LOOPBACK:
		Q_strncpyz( s, "loopback", sizeof( s ) );
		break;
	case NA_IP:
		{
			const netadr_ipv4_t *adr4 = &a->address.ipv4;
			Q_snprintfz( s, sizeof( s ), "%i.%i.%i.%i:%hu", adr4->ip[0], adr4->ip[1], adr4->ip[2], adr4->ip[3], BigShort( adr4->port ) );
			break;
		}
	case NA_IP6:
		{
			const netadr_ipv6_t *adr6 = &a->address.ipv6;
			Q_snprintfz( s, sizeof( s ), "[%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x]:%hu",
				adr6->ip[ 0], adr6->ip[ 1], adr6->ip[ 2], adr6->ip[ 3], adr6->ip[ 4], adr6->ip[ 5], adr6->ip[ 6], adr6->ip[ 7],
				adr6->ip[ 8], adr6->ip[ 9], adr6->ip[10], adr6->ip[11], adr6->ip[12], adr6->ip[13], adr6->ip[14], adr6->ip[15],
				BigShort( adr6->port ) );
			break;
		}
	case NA_SDR:
		{
			Q_snprintfz( s, sizeof( s ), "steam:%llu", a->address.steamid );
			break;
		}

	default:
		assert( false );
		Q_strncpyz( s, "unknown", sizeof( s ) );
		break;
	}

	return s;
}

/*
* NET_CompareBaseAddress
* 
* Compares without the port
*/
bool NET_CompareBaseAddress( const netadr_t *a, const netadr_t *b )
{
	if( a->type != b->type )
		return false;

	switch( a->type )
	{
	case NA_LOOPBACK:
		return true;

	case NA_IP:
		{
			const netadr_ipv4_t *addr1 = &a->address.ipv4;
			const netadr_ipv4_t *addr2 = &b->address.ipv4;
			if( addr1->ip[0] == addr2->ip[0] && addr1->ip[1] == addr2->ip[1] && addr1->ip[2] == addr2->ip[2] && addr1->ip[3] == addr2->ip[3] )
				return true;
			return false;
		}

	case NA_IP6:
		{
			const netadr_ipv6_t *addr1 = &a->address.ipv6;
			const netadr_ipv6_t *addr2 = &b->address.ipv6;
			return ( ( memcmp( addr1->ip, addr2->ip, sizeof( addr1->ip ) ) == 0 && addr1->scope_id == addr2->scope_id ) ? true : false );
		}
	case NA_SDR:
		return a->address.steamid == b->address.steamid;

	default:
		assert( false );
		return false;
	}
}

/*
* NET_GetAddressPort
* 
* Return the port of the network address (if relevant), or 0
*/
unsigned short NET_GetAddressPort( const netadr_t *address )
{
	switch( address->type )
	{
	case NA_IP:
		return BigShort( address->address.ipv4.port );

	case NA_IP6:
		return BigShort( address->address.ipv6.port );

	default:
		return 0;
	}
}

/*
* NET_SetAddressPort
* 
* Set the port of the network address
*/
void NET_SetAddressPort( netadr_t *address, unsigned short port )
{
	switch( address->type )
	{
	case NA_IP:
		address->address.ipv4.port = BigShort( port );
		break;

	case NA_IP6:
		address->address.ipv6.port = BigShort( port );
		break;

	default:
		break;
	}
}

/*
* NET_CompareAddress
* 
* Compares with the port
*/
bool NET_CompareAddress( const netadr_t *a, const netadr_t *b )
{
	if( a->type != b->type )
		return false;

	switch( a->type )
	{
	case NA_LOOPBACK:
		return true;

	case NA_IP:
		{
			const netadr_ipv4_t *addr1 = &a->address.ipv4;
			const netadr_ipv4_t *addr2 = &b->address.ipv4;

			if( addr1->ip[0] == addr2->ip[0] && addr1->ip[1] == addr2->ip[1] && addr1->ip[2] == addr2->ip[2] && addr1->ip[3] == addr2->ip[3] &&
				BigShort( addr1->port ) == BigShort( addr2->port ) )
			{
				return true;
			}
			return false;
		}

	case NA_IP6:
		{
			const netadr_ipv6_t *addr1 = &a->address.ipv6;
			const netadr_ipv6_t *addr2 = &b->address.ipv6;

			if( memcmp( addr1->ip, addr2->ip, sizeof( addr1->ip ) ) == 0 &&
				addr1->scope_id == addr2->scope_id &&
				BigShort( addr1->port ) == BigShort( addr2->port ) )
			{
				return true;
			}

			return false;
		}

	case NA_SDR:
		return a->address.steamid == b->address.steamid;

	default:
		assert( false );
		return false;
	}
}

/*
* NET_InitAddress
*/
void NET_InitAddress( netadr_t *address, netadrtype_t type )
{
	memset( address, 0, sizeof( *address ) );
	address->type = type;
}

/*
* NET_BroadcastAddress
*/
void NET_BroadcastAddress( netadr_t *address, int port )
{
	memset( address, 0, sizeof( *address ) );
	address->type = NA_IP;
	*(int*)address->address.ipv4.ip = htonl( INADDR_BROADCAST );
	address->address.ipv4.port = BigShort( port );
}

/*
* ParseAddressString
*/
static bool ParseAddressString( const char *str, char* addr_buff, size_t addr_buff_size, char* port_buff, size_t port_buff_size, int *addr_family  )
{
	const char* addr_start;
	const char* addr_end = NULL;
	const char* port_name = "0";
	int family = AF_UNSPEC;
	size_t addr_length;

	// If it's a bracketed IPv6 address
	if( str[0] == '[' )
	{
		const char* end_bracket = strchr( str, ']' );

		if( end_bracket == NULL )
			return false;

		// If there's something else than a colon after the closing bracket
		if( end_bracket[1] != ':' && end_bracket[1] != '\0' )
			return false;

		// If there's a port number after the address
		if( end_bracket[1] == ':' )
			port_name = end_bracket + 2;

		family = AF_INET6;
		addr_start = str + 1;
		addr_end = end_bracket;
	}
	else
	{
		const char *first_colon;

		addr_start = str;

		// If it's a numeric non-bracket IPv6 address (-> no port),
		// or it's a numeric IPv4 address, or a name, with a port
		first_colon = strchr( str, ':' );
		if( first_colon != NULL )
		{
			const char* last_colon = strrchr( first_colon + 1, ':' );

			// If it's an numeric IPv4 address, or a name, with a port
			if( last_colon == NULL )
			{
				addr_end = first_colon;
				port_name = first_colon + 1;
			}
			else
				family = AF_INET6;
		}
	}

	if( addr_end != NULL )
		addr_length = addr_end - addr_start;
	else
		addr_length = strlen( addr_start );

	// Check the address length
	if( addr_length >= addr_buff_size )
		return false;

	memcpy( addr_buff, addr_start, addr_length );
	addr_buff[ addr_length ] = '\0';

	Q_strncpyz( port_buff, port_name, port_buff_size );

	*addr_family = family;

	return true;
}

/*
* ResolveAddressString
*/
static struct addrinfo *ResolveAddressString( const char *s )
{
	char addr_copy[128];
	char port_copy[8];
	const char *str;
	int addr_family;

	assert( s );

	if( strlen( s ) >= sizeof( addr_copy ) / sizeof( char ) )
	{
		NET_SetErrorString( "String too long" );
		return NULL;
	}

	str = ( s[0] == '\0' ? "0.0.0.0" : s );
	if( ParseAddressString( str, addr_copy, sizeof( addr_copy ), port_copy, sizeof( port_copy ), &addr_family ) )
	{
		struct addrinfo hints;
		struct addrinfo *addrinf = NULL;
		int err;

		memset( &hints, 0, sizeof( hints ) );
		hints.ai_family = addr_family;
		hints.ai_socktype = SOCK_DGRAM;
		//hints.ai_flags = AI_NUMERICHOST;

		err = getaddrinfo( addr_copy, port_copy, &hints, &addrinf );
		if( err == 0 && addrinf != NULL )
			return addrinf;

		if( addrinf != NULL )
			freeaddrinfo( addrinf );
		NET_SetErrorString( "Host not found" );
	}
	else
	{
		NET_SetErrorString( "Invalid address string" );
	}

	return NULL;
}

/*
* StringToSockaddress
*/
static bool StringToSockaddress( const char *s, struct sockaddr_storage *sadr )
{
	struct addrinfo *addrinf;

	assert( s );
	assert( sadr );

	addrinf = ResolveAddressString( s );
	if( !addrinf )
		return false;

	memcpy( sadr, addrinf->ai_addr, addrinf->ai_addrlen );
	freeaddrinfo( addrinf );
	return true;
}


/*
* NET_StringToAddress
*/
bool NET_StringToAddress( const char *s, netadr_t *address )
{
	struct sockaddr_storage sadr;

	assert( s );
	assert( address );

	memset( address, 0, sizeof( *address ) );

	if ( !strncmp( s, "steam:", 6 ) )
	{
		address->type = NA_SDR;
		address->address.steamid = atoll( s + 6 );
		return true;
	}

	if( !StringToSockaddress( s, &sadr ) )
	{
		address->type = NA_NOTRANSMIT;
		return false;
	}

	SockaddressToAddress( (struct sockaddr*)&sadr, address );

	return true;
}

/*
* NET_StringToAddresses
*
* Resolves up to one IPv4 and one IPv6 address using a single getaddrinfo lookup.
*/
size_t NET_StringToAddresses( const char *s, netadr_t *addresses, size_t max_addresses )
{
	struct addrinfo *addrinf, *p;
	bool has_ipv4 = false, has_ipv6 = false;
	size_t count = 0;

	assert( s );

	if( max_addresses == 0 )
		return 0;

	assert( addresses );

	if( !strncmp( s, "steam:", 6 ) )
	{
		memset( &addresses[0], 0, sizeof( addresses[0] ) );
		addresses[0].type = NA_SDR;
		addresses[0].address.steamid = atoll( s + 6 );
		return 1;
	}

	addrinf = ResolveAddressString( s );
	if( !addrinf )
		return 0;

	for( p = addrinf; p != NULL && count < max_addresses; p = p->ai_next )
	{
		netadr_t adr;

		if( p->ai_family == AF_INET )
		{
			if( has_ipv4 || !p->ai_addr || p->ai_addrlen < sizeof( struct sockaddr_in ) )
				continue;
		}
		else if( p->ai_family == AF_INET6 )
		{
			if( has_ipv6 || !p->ai_addr || p->ai_addrlen < sizeof( struct sockaddr_in6 ) )
				continue;
		}
		else
		{
			continue;
		}

		memset( &adr, 0, sizeof( adr ) );
		if( p->ai_addr->sa_family != p->ai_family || !SockaddressToAddress( p->ai_addr, &adr ) )
			continue;

		if( adr.type == NA_IP )
			has_ipv4 = true;
		else if( adr.type == NA_IP6 )
			has_ipv6 = true;
		else
			continue;

		addresses[count++] = adr;

		if( has_ipv4 && has_ipv6 )
			break;
	}

	freeaddrinfo( addrinf );
	if( count == 0 )
		NET_SetErrorString( "Host not found" );

	return count;
}

/*
* NET_IsLocalAddress
*/
bool NET_IsLocalAddress( const netadr_t *address )
{
	switch( address->type )
	{
	case NA_LOOPBACK:
		return true;

	case NA_IP:
		if( address->address.ipv4.ip[0] == 127 && address->address.ipv4.ip[1] == 0 )
			return true;
		// TODO: Check for own external IP address?
		return false;

	case NA_IP6:
		return ( memcmp( address->address.ipv6.ip, &in6addr_loopback.s6_addr, sizeof( address->address.ipv6.ip ) ) == 0 ) ? true : false;

	default:
		return false;
	}
}

/*
* NET_IsAnyAddress
*/
bool NET_IsAnyAddress( const netadr_t *address )
{
	switch( address->type )
	{
	case NA_IP:
		return ( *(unsigned int*)address->address.ipv4.ip == htonl( INADDR_ANY ) ? true : false );

	case NA_IP6:
		return ( memcmp( address->address.ipv6.ip, &in6addr_any.s6_addr, sizeof( address->address.ipv6.ip ) ) == 0 ) ? true : false;

	default:
		return false;
	}
}

/*
* NET_IsLANAddress
*
* FIXME: This function apparently doesn't support CIDR
*/
bool NET_IsLANAddress( const netadr_t *address )
{
	if( NET_IsLocalAddress( address ) )
		return true;

	switch( address->type )
	{
	case NA_IP:
		{
			const netadr_ipv4_t *addr4 = &address->address.ipv4;

			// RFC1918:
			// 10.0.0.0        -   10.255.255.255  (10/8 prefix)
			// 172.16.0.0      -   172.31.255.255  (172.16/12 prefix)
			// 192.168.0.0     -   192.168.255.255 (192.168/16 prefix)
			if( addr4->ip[0] == 10 )
				return true;
			if( addr4->ip[0] == 172 && ( addr4->ip[1]&0xf0 ) == 16 )
				return true;
			if( addr4->ip[0] == 192 && addr4->ip[1] == 168 )
				return true;
		}

	case NA_IP6:
		{
			const netadr_ipv6_t *addr6 = &address->address.ipv6;

			// Local addresses are either the loopback adress (tested earlier), or fe80::/10
			if ( addr6->ip[0] == 0xFE && ( addr6->ip[1] & 0xC0 ) == 0x80 ) {
				return true;
			}

			// private address space
			if ( ( addr6->ip[0] & 0xFE ) == 0xFC ) {
				return true;
			}
		}

	default:
		return false;
	}

	return false;
}

/*
* NET_ShowIP
*/
void NET_ShowIP( void )
{
	int i;

	for( i = 0; i < numIP; i++ )
		Com_Printf( "IP: %i.%i.%i.%i\n", localIP[i][0], localIP[i][1], localIP[i][2], localIP[i][3] );
}

/*
* NET_ErrorString
*/
const char *NET_ErrorString( void )
{
	return errorstring;
}

/*
* NET_SetErrorString
*/
void NET_SetErrorString( const char *format, ... )
{
	va_list	argptr;
	char msg[MAX_PRINTMSG];

	va_start( argptr, format );
	Q_vsnprintfz( msg, sizeof( msg ), format, argptr );
	va_end( argptr );

	Q_strncpyz( errorstring, msg, sizeof( errorstring ) );
}

/*
* NET_SetErrorStringFromLastError
*/
void NET_SetErrorStringFromLastError( const char *function )
{
	const char* errorstring = GetLastErrorString();
	if( function )
	{
		NET_SetErrorString( "%s: %s", function, errorstring );
	}
	else
	{
		NET_SetErrorString( "%s", errorstring );
	}
}

/*
* NET_SocketTypeToString
*/
const char *NET_SocketTypeToString( socket_type_t type )
{
	switch( type )
	{
	case SOCKET_LOOPBACK:
		return "loopback";

	case SOCKET_UDP:
		return "UDP";

#ifdef TCP_SUPPORT
	case SOCKET_TCP:
		return "TCP";
#endif

	default:
		return "unknown";
	}
}

/*
* NET_SocketToString
*/
const char *NET_SocketToString( const socket_t *socket )
{
	return va( "%s %s", NET_SocketTypeToString( socket->type ), ( socket->server ? "server" : "client" ) );
}

#ifdef TCP_SUPPORT
/*
* NET_Listen
*/
bool NET_Listen( const socket_t *socket )
{
	assert( socket->open );

	switch( socket->type )
	{
	case SOCKET_TCP:
		return NET_TCP_Listen( socket );

	case SOCKET_LOOPBACK:
	case SOCKET_UDP:
	default:
		assert( false );
		NET_SetErrorString( "Unsupported socket type" );
		return false;
	}
}

/*
* NET_Connect
*/
connection_status_t NET_Connect( socket_t *socket, const netadr_t *address )
{
	assert( socket->open && !socket->connected );
	assert( address );

	switch( socket->type )
	{
	case SOCKET_TCP:
		return NET_TCP_Connect( socket, address );

	case SOCKET_LOOPBACK:
	case SOCKET_UDP:
	default:
		assert( false );
		NET_SetErrorString( "Unsupported socket type" );
		return CONNECTION_FAILED;
	}
}

/*
* NET_CheckConnect
*/
connection_status_t NET_CheckConnect( socket_t *socket )
{
	assert( socket->open );

	if( socket->connected )
		return CONNECTION_SUCCEEDED;

	switch( socket->type )
	{
	case SOCKET_TCP:
		return NET_TCP_CheckConnect( socket );

	case SOCKET_LOOPBACK:
	case SOCKET_UDP:
	default:
		assert( false );
		NET_SetErrorString( "Unsupported socket type" );
		return CONNECTION_FAILED;
	}
}

/*
* NET_Accept
*/
int NET_Accept( const socket_t *socket, socket_t *newsocket, netadr_t *address )
{
	assert( socket && socket->open );
	assert( newsocket );
	assert( address );

	switch( socket->type )
	{
	case SOCKET_TCP:
		return NET_TCP_Accept( socket, newsocket, address );

	case SOCKET_LOOPBACK:
	case SOCKET_UDP:
	default:
		assert( false );
		NET_SetErrorString( "Unsupported socket type" );
		return false;
	}
}
#endif

/*
* NET_OpenSocket
*/
bool NET_OpenSocket( socket_t *socket, socket_type_t type, const netadr_t *address, bool server )
{
	assert( !socket->open );
	assert( address );

	switch( type )
	{
	case SOCKET_LOOPBACK:
		return NET_Loopback_OpenSocket( socket, address, server );

#ifdef TCP_SUPPORT
	case SOCKET_TCP:
#endif
	case SOCKET_UDP:
		return NET_IP_OpenSocket( socket, address, type, server );

	default:
		assert( false );
		NET_SetErrorString( "Unknown socket type" );
		return false;
	}
}

/*
* NET_CloseSocket
*/
void NET_CloseSocket( socket_t *socket )
{
	// an SDR socket still owns a receive ring after the peer tears the connection down, and those
	// transitions clear open on their own, so it has to fall through to its close handler anyway
	if( !socket->open && socket->type != SOCKET_SDR )
		return;

	switch( socket->type )
	{
	case SOCKET_LOOPBACK:
		NET_Loopback_CloseSocket( socket );
		break;

	case SOCKET_UDP:
		NET_UDP_CloseSocket( socket );
		break;
	case SOCKET_SDR:
		NET_SDR_CloseSocket( socket );
		break;

#ifdef TCP_SUPPORT
	case SOCKET_TCP:
		NET_TCP_CloseSocket( socket );
		break;
#endif

	default:
		assert( false );
		NET_SetErrorString( "Unknown socket type" );
		break;
	}
}

/*
* NET_SetSocketNoDelay
*/
int NET_SetSocketNoDelay( socket_t *socket, int nodelay )
{
	switch( socket->type )
	{
	case SOCKET_LOOPBACK:
		break;
	case SOCKET_UDP:
		break;
#ifdef TCP_SUPPORT
	case SOCKET_TCP:
		return NET_TCP_SetNoDelay( socket, nodelay );
#endif
	default:
		assert( false );
		NET_SetErrorString( "Unknown socket type" );
		return -1;
	}
	return 0;
}

/*
* NET_Sleep
*/
void NET_Sleep( int msec, socket_t *sockets[] )
{
	struct timeval timeout;
	fd_set fdset;
	int i;
	int fdmax = 0;
	bool sdr = false;
	int shimFd = -1;

	TracyCZoneN( ctx, "NET_Sleep", 1 );

	if( !sockets || !sockets[0] ) {
		TracyCZoneEnd( ctx );
		return;
	}

	FD_ZERO( &fdset );

	for( i = 0; sockets[i]; i++ )
	{
		switch( sockets[i]->type )
		{
		case SOCKET_UDP:
#ifdef TCP_SUPPORT
		case SOCKET_TCP:
#endif
			assert( sockets[i]->open );
			assert( sockets[i]->handle > 0 );
			FD_SET( (unsigned)sockets[i]->handle, &fdset ); // network socket
			fdmax = max( (int)sockets[i]->handle, fdmax );
			break;
		case SOCKET_SDR:
			// no assert on open: an SDR socket is buffering during the handshake, before
			// the accept RPC has come back and set open
			sdr = true;
			break;

		default:
			Com_Printf( "Warning: Invalid socket type on Sys_NET_Sleep\n" );
			TracyCZoneEnd( ctx );
			return;
		}
	}

	if( sdr ) {
		// anything already staged means the caller has work waiting and should not sleep at all
		for( i = 0; sockets[i]; i++ ) {
			if( sockets[i]->type != SOCKET_SDR )
				continue;
			if( SDR_RING_USED( sockets[i]->buffer ) >= sizeof( struct sdr_frame_hdr_s ) ) {
				TracyCZoneEnd( ctx );
				return;
			}
		}

		shimFd = STEAMSHIM_pollFd();
		if( shimFd >= 0 ) {
			FD_SET( (unsigned)shimFd, &fdset );
			fdmax = max( shimFd, fdmax );
		} else if( msec > NET_SDR_POLL_MSEC ) {
			msec = NET_SDR_POLL_MSEC;
		}
	}

	timeout.tv_sec = msec / 1000;
	timeout.tv_usec = ( msec % 1000 ) * 1000;
	select( fdmax + 1, &fdset, NULL, NULL, &timeout );

	// decode whatever woke us, so the caller's following NET_GetPacket finds it staged
	if( sdr && ( shimFd < 0 || FD_ISSET( shimFd, &fdset ) ) )
		STEAMSHIM_dispatch();

	TracyCZoneEnd( ctx );
}

/*
* NET_Monitor
* Monitors the given sockets with the given timeout in milliseconds
* It ignores closed and loopback sockets.
* Calls the callback function read_cb(socket_t *) with the socket as parameter when incoming data was detected on it
* Calls the callback function write_cb(socket_t *) with the socket as parameter when the socket is ready to accept outgoing data
* Calls the callback function exception_cb(socket_t *) with the socket as parameter when a socket exception was detected on that socket
* For both callbacks, NULL can be passed. When NULL is passed for the exception_cb, no exception detection is performed
* Incoming data is always detected, even if the 'read_cb' callback was NULL.
*/
int NET_Monitor( int msec, socket_t *sockets[], void (*read_cb)(socket_t *, void*), void (*write_cb)(socket_t *, void*), void (*exception_cb)(socket_t *, void*), void *privatep[] )
{
	struct timeval timeout;
	fd_set fdsetr, fdsetw, fdsete;
	fd_set *p_fdsetw = NULL, *p_fdsete = NULL;
	int i, ret;
	int fdmax = 0;

	if( !sockets || !sockets[0] )
		return 0;

	FD_ZERO( &fdsetr );
	if( write_cb ) {
		FD_ZERO( &fdsetw );
		p_fdsetw = &fdsetw;
	}
	if( exception_cb ) {
		FD_ZERO( &fdsete );
		p_fdsete = &fdsete;
	}

	for( i = 0; sockets[i]; i++ )
	{
		if (!sockets[i]->open)
			continue;
		switch( sockets[i]->type )
		{
		case SOCKET_UDP:
#ifdef TCP_SUPPORT
		case SOCKET_TCP:
#endif
			assert( sockets[i]->handle > 0 );
			fdmax = max( (int)sockets[i]->handle, fdmax );
			FD_SET( sockets[i]->handle, &fdsetr ); // network socket
			if( p_fdsetw )
				FD_SET( sockets[i]->handle, p_fdsetw );
			if( p_fdsete )
				FD_SET( sockets[i]->handle, p_fdsete );
			break;
		case SOCKET_LOOPBACK:
		default:
			continue;
		}
	}

	timeout.tv_sec = msec / 1000;
	timeout.tv_usec = ( msec % 1000 ) * 1000;
	ret = select( fdmax+1, &fdsetr, p_fdsetw, p_fdsete, &timeout );
	if ( ( ret > 0) && ( read_cb || write_cb || exception_cb ) ) {
		// Launch callbacks
		for( i = 0; sockets[i]; i++ ) {
			if (!sockets[i]->open)
				continue;

			switch( sockets[i]->type ) {
			case SOCKET_UDP:
#ifdef TCP_SUPPORT
			case SOCKET_TCP:
#endif
				if ( (exception_cb) && (FD_ISSET(sockets[i]->handle, p_fdsete )) ) {
					exception_cb(sockets[i], privatep ? privatep[i] : NULL);
				}
				if ( (read_cb) && (FD_ISSET(sockets[i]->handle, &fdsetr )) ) {
					read_cb(sockets[i], privatep ? privatep[i] : NULL);
				}
				if ( (write_cb) && (FD_ISSET(sockets[i]->handle, p_fdsetw )) ) {
					write_cb(sockets[i], privatep ? privatep[i] : NULL);
				}
				break;
			case SOCKET_LOOPBACK:
			default:
				continue;
			}
		}
	}
	return ret;
}

/*
* NET_SendFile
*/
int64_t NET_SendFile( const socket_t *socket, int file, size_t offset, size_t count, const netadr_t *address )
{
	int ret, err;

	assert( socket->open );

	if( !socket->open )
		return -1;

	if( address->type == NA_NOTRANSMIT )
		return -1;

#ifndef TCP_SUPPORT
	return -1;
#else
	if( socket->type != SOCKET_TCP )
		return -1;

	ret = Sys_NET_SendFile( socket->handle, file, offset, count );
	if( ret == SOCKET_ERROR )
	{
		NET_SetErrorStringFromLastError( "sendfile" );

		err = Sys_NET_GetLastError();
		if( err == NET_ERR_WOULDBLOCK || err == NET_ERR_CONNRESET )  // would block
			return 0;

		return -1;
	}

	return ret;
#endif
}

/*
* NET_Init
*/
void NET_Init( void )
{
	assert( !net_initialized );

	Sys_NET_Init();

	GetLocalAddress();

	net_initialized = true;
}

/*
* NET_Shutdown
*/
void NET_Shutdown( void )
{
	if( !net_initialized )
		return;

	errorstring[0] = '\0';

	Sys_NET_Shutdown();

	// receive rings belong to whoever declared the socket_t; they are freed by NET_CloseSocket,
	// which CL_Shutdown and SV_ShutdownGame reach for every SDR socket they own

	net_initialized = false;
}
