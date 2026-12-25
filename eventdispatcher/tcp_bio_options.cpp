// Copyright (c) 2012-2026  Made to Order Software Corp.  All Rights Reserved
//
// https://snapwebsites.org/project/eventdispatcher
// contact@m2osw.com
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

/** \file
 * \brief Event dispatch class.
 *
 * Class used to handle events.
 */

// make sure we use OpenSSL with multi-thread support
// (TODO: move to .cpp once we have the impl!)
#define OPENSSL_THREAD_DEFINES

// self
//
#include    "eventdispatcher/tcp_bio_options.h"

#include    "eventdispatcher/tcp_private.h"
#include    "eventdispatcher/exception.h"


// OpenSSL
//
#include    <openssl/bio.h>
#include    <openssl/err.h>


// C++
//
#include    <memory>
#include    <numeric>


// last include
//
#include    <snapdev/poison.h>




#ifndef OPENSSL_THREADS
#error "OPENSSL_THREADS is not defined. Snap! requires support for multiple threads in OpenSSL."
#endif

namespace ed
{




/** \brief Set the mode the server listen on.
 *
 * The server can open a socket in plain mode or secure (encrypted) mode.
 *
 * We currently support the following modes:
 *
 * \li ed::mode_t::MODE_ALWAYS_SECURE -- use an encrypted connection;
 *     if the certificate cannot be verified, fail the connection;
 * \li ed::mode_t::MODE_SECURE -- use an encrypted connection; even when
 *     the certificate cannot be verified (i.e. works with snakeoil
 *     certificates);
 * \li ed::mode_t::MODE_PLAIN -- use a plain connection (no encryption
 *     at all).
 *
 * Note that MODE_SECURE is exactly the same as the MODE_ALWAYS_SECURE
 * when used by a server. There is no certificate to verify on that end.
 *
 * The mode is set to ed::mode_t::MODE_PLAIN by default. Most of our
 * services are used locally and do not absolutely require encryption
 * which can really slowdown a service.
 *
 * \param[in] mode  The mode to create the server in.
 */
void tcp_bio_options_base::set_mode(mode_t mode)
{
    f_mode = mode;
}


/** \brief Retrieve the connection mode.
 *
 * This function returns the connection mode defined in this object.
 * By default it is set to ed::mode_t::MODE_PLAIN, meaning that no
 * encryption is used.
 *
 * \return The mode.
 */
mode_t tcp_bio_options_base::get_mode() const
{
    return f_mode;
}


/** \brief Add one protocol supported by a BIO object.
 *
 * This function adds one protocol that a client trying to connect to
 * an HTTP server knows. Similarly, it adds one protocol that a server
 * will accept. The order is important since the first match is the
 * one used.
 *
 * Some of the known protocol:
 * * "h2" for HTTP/2
 * * "http/1.1" for HTTP/1.1
 * * "grpc-exp" for gRPC communication over HTTP/2
 * * "x-amzn-mqtt-ca" (or "mqtt") for Amazon Web Services IoT Core Standard
 * * "STARTTLS" for SMTP/IMAP/POP3
 * * "webrtc", "c-webrtc"
 * * "dot"
 * * "doq"
 * * "acme-tls/1"
 * * "stun.turn", "stun.nat-discovery"
 * * "smb"
 *
 * The idea is to avoid trying an HTTP/1.1 and Upgrade: ... to HTTP/2.
 * That does not work well with modern HTTP servers.
 *
 * You want to call the function once per protocol that your client/server
 * supports.
 *
 * \note
 * The \p mark_as_default flag can always be set to true in which case the
 * last protocol added is marked as the default. It is wise to only mark
 * one protocol as the default to make it clear which one is the default.
 * If none of the protocols are marked as the default, then no default
 * gets defined.
 *
 * \param[in] protocol  The name of one protocol.
 * \param[in] mark_as_default  Whether to mark that protocol as the default.
 */
void tcp_bio_options_base::add_alpn(std::string const & protocol, bool mark_as_default)
{
    if(protocol.empty())
    {
        throw invalid_parameter("an ALPN protocol name cannot be the empty string.");
    }
    if(protocol.length() > 255)
    {
        throw invalid_parameter(
              "an ALPN protocol name cannot be more than 255 characters; \""
            + protocol
            + "\" is invalid.");
    }

    f_alpn.push_back(protocol);

    if(mark_as_default)
    {
        f_default_alpn = protocol;
    }
}


/** \brief Clear all the ALPN entries.
 *
 * This function clears all the ALPN that added earlier. It also clears
 * the default protocol.
 */
void tcp_bio_options_base::clear_alpn()
{
    f_alpn.clear();
    f_default_alpn.clear();
}


/** \brief Retrieve the list of protocols.
 *
 * This function returns a reference to the list of protocols defined
 * in ALPN list.
 *
 * \return A reference to the internal list of ALPN protocol names.
 */
advgetopt::string_list_t const & tcp_bio_options_base::get_alpn() const
{
    return f_alpn;
}


/** \brief Get the ALPN buffer to send via SSL.
 *
 * The ALPN list of strings is transferred to the server as a block
 * of P-strings (like a Pascal ShortString). This function generates
 * that block.
 *
 * \return A buffer with all the ALPN strings transformed in P-strings.
 */
std::string tcp_bio_options_base::get_alpn_buffer() const
{
    std::string result;

    if(!f_alpn.empty())
    {
        std::size_t const size(std::accumulate(
              f_alpn.begin()
            , f_alpn.end()
            , f_alpn.size()
            , [](std::size_t init, std::string const & alpn)
            {
                return init + alpn.length();
            }));
        result.reserve(size);

        for(auto const & alpn : f_alpn)
        {
            result += static_cast<char>(alpn.size());
            result += alpn;
        }
    }

    return result;
}


/** \brief Return the protocol marked as the default.
 *
 * When you add protocols, one of them can be marked as the default.
 * This function returns that string.
 *
 * \return The protocol marked as the default in add_alpn().
 */
std::string const & tcp_bio_options_base::get_default_alpn() const
{
    return f_default_alpn;
}










/** \brief Set the maximum number of waiting connections.
 *
 * When a server listens on a port, it receives connections in a small
 * stack. This function defines the size of that stack. By default it
 * is set to 5.
 *
 * In older kernel (before Ubuntu 20.04) the maximum was 128. Since
 * then it was increased to 4096. You should be able to see the maximum
 * using:
 *
 * \code
 *     sysctl net.core.somaxconn
 *       -- or --
 *     cat /proc/sys/net/ipv4/tcp_max_syn_backlog
 * \endcode
 *
 * Our functions to not verify the number you pass. The kernel will,
 * however, clamp the value to the maximum if larger or set to -1.
 *
 * \param[in] max  The new maximum number of waiting connections.
 */
void tcp_bio_server_options::set_max_connections(int max)
{
    f_max_connections = max;
}


/** \brief Get the maximum number of connections.
 *
 * When a server listens for connections, it may not have time to immediately
 * accept all of them. This number defines the maximum number of clients
 * that will be waiting for a connection.
 *
 * \return The maximum number of connections waiting for an accept() call.
 */
int tcp_bio_server_options::get_max_connections() const
{
    return f_max_connections;
}


/** \brief Set whether the address can be reused.
 *
 * By default, when a server listens on an address:port combo, it takes
 * its time to release that combo. This is on purpose to avoid spurious
 * connections to the new service. However, if your system only allows
 * that one service to use that address:port, then there isn't much
 * point to the slow release. It will also prevent a quick restart of
 * your service on a crash (i.e. a listen on the same address:port
 * fails with BUSY).
 *
 * \note
 * If not set to true, the system waits up to TIME_WAIT which by default
 * is 1 minute. You can see the current value on your system using:
 * \p
 * \code
 * $ systctl net.ipv4.tcp_fin_timeout
 * net.ipv4.tcp_fin_timeout = 60
 * \endcode
 *
 * \param[in] reuse_addr  Whether to immediately allow the reuse of
 * the address or not.
 */
void tcp_bio_server_options::set_reuse_addr(bool reuse_addr)
{
    f_reuse_addr = reuse_addr;
}


/** \brief Check whether the address will be reused or not.
 *
 * This function returns the state of the reuse address flag.
 *
 * If true, then the address:port combo will immediately be available for
 * reuse upon a close + socket/bind/listen. If false, then a quick restart
 * of your service is likely not possible.
 *
 * \return true if the address:port combo can be immediately reused.
 */
bool tcp_bio_server_options::get_reuse_addr() const
{
    return f_reuse_addr;
}


/** \brief Allow the reuse of an address:port combo by a user.
 *
 * Linux has a form of load balancer which will send connections to a
 * different process listening to the same address:port combo. This
 * is rarely useful on a small server (not very many CPUs). But it can
 * be useful to distribute connections between many workers with minimal
 * work. At the same time, this is very similar to having a separate
 * thread (or thread worker or even a coroutine) pick up a connection
 * and working on it.
 */
void tcp_bio_server_options::set_reuse_port(bool reuse_port)
{
    f_reuse_port = reuse_port;
}


/** \brief Whether the reuse of the same port is allowed or not.
 *
 * Linux allows the reuse of the same port by the same user to allow
 * for connection distribution between workers. This function tells
 * you whether the port is being reused or not.
 *
 * \return true if the reuse port flag is true.
 */
bool tcp_bio_server_options::get_reuse_port() const
{
    return f_reuse_port;
}


/** \brief Set the certificate for this connection.
 *
 * This function sets up the full filename of certificate for this
 * connection. The BIO system reads that file to setup the SSL
 * encryption on your server.
 *
 * \note
 * You need to specify a private key as well to get the encryption
 * going. Otherwise the server fails initializing.
 *
 * \param[in] certificate  The certificate to load.
 */
void tcp_bio_server_options::set_certificate(std::string const & certificate)
{
    f_certificate = certificate;
}


/** \brief Get the certificate filename and path.
 *
 * This function returns the certificate full path and filename. This
 * file is automatically loaded by the BIO system if specified.
 */
std::string const & tcp_bio_server_options::get_certificate() const
{
    return f_certificate;
}


/** \brief Define the private key used for this server connections.
 *
 * The private key defines the full path and filename to the file that
 * the BIO system has to load to accept encrypted connections.
 *
 * \note
 * For a server initialization to work, you need to define a certificate
 * and a private key.
 *
 * \param[in] private_key  The path and filename to the service private key.
 */
void tcp_bio_server_options::set_private_key(std::string const & private_key)
{
    f_private_key = private_key;
}


/** \brief Retrieve the full filename name to the private key.
 *
 * This function returns a reference to the full path and filename
 * to the private key used to create an encrypted connection.
 *
 * \return A reference to the private key filename.
 */
std::string const & tcp_bio_server_options::get_private_key() const
{
    return f_private_key;
}








/** \brief Specify the depth of SSL certificate verification.
 *
 * When verifying a certificate, you may end up with a very long chain.
 * In most cases, a very long chain is not sensible and probably means
 * something fishy is going on. For this reason, this is verified here.
 *
 * The default is 4. Some people like to use 5 or 6. The full range
 * allows for way more, although really it should be very much
 * limited.
 *
 * \exception
 * This function accepts a number between 1 and 100. Any number outside
 * of that range and this exception is raised.
 *
 * \param[in] depth  The depth for the verification of certificates.
 */
void tcp_bio_client_options::set_verification_depth(size_t depth)
{
    if(depth == 0
    || depth > MAX_VERIFICATION_DEPTH)
    {
        throw invalid_parameter("the depth parameter must be defined between 1 and 100 inclusive");
    }

    f_verification_depth = depth;
}


/** \brief Retrieve the verification maximum depth allowed.
 *
 * This function returns the verification depth parameter. This number
 * will always be between 1 and 100 inclusive.
 *
 * The inclusive maximum is actually defined as MAX_VERIFICATION_DEPTH.
 *
 * The default depth is 4.
 *
 * \return The current verification depth.
 */
size_t tcp_bio_client_options::get_verification_depth() const
{
    return f_verification_depth;
}


/** \brief Change the SSL options.
 *
 * This function sets the SSL options to the new \p ssl_options
 * values.
 *
 * By default the bio_client forbids:
 *
 * * SSL version 2
 * * SSL version 3
 * * TLS version 1.0
 * * SSL compression
 *
 * which are parameter that are known to create security issues.
 *
 * To make it easier to add options to the defaults, the class
 * offers the DEFAULT_SSL_OPTIONS option. Just add and remove
 * bits starting from that value.
 *
 * \param[in] ssl_options  The new SSL options.
 */
void tcp_bio_client_options::set_ssl_options(ssl_options_t ssl_options)
{
    f_ssl_options = ssl_options;
}


/** \brief Retrieve the current SSL options.
 *
 * This function can be used to add and remove SSL options to
 * bio_client connections.
 *
 * For example, to also prevent TLS 1.1, add the new flag:
 *
 * \code
 *      bio.set_ssl_options(bio.get_ssl_options() | SSL_OP_NO_TLSv1_1);
 * \endcode
 *
 * And to allow compression, remove a flag which is set by default:
 *
 * \code
 *      bio.set_ssl_options(bio.get_ssl_options() & ~(SSL_OP_NO_COMPRESSION));
 * \endcode
 *
 * \return The current SSL options.
 */
ssl_options_t tcp_bio_client_options::get_ssl_options() const
{
    return f_ssl_options;
}


/** \brief Change the default path to SSL certificates.
 *
 * By default, we define the path to the SSL certificate as defined
 * on Ubuntu. This is under "/etc/ssl/certs".
 *
 * This function let you change that path to another one. Maybe you
 * would prefer to not allow all certificates to work in your
 * circumstances.
 *
 * \param[in] path  The new path to SSL certificates used to verify
 *                  secure connections.
 */
void tcp_bio_client_options::set_ssl_certificate_path(std::string const path)
{
    f_ssl_certificate_path = path;
}


/** \brief Return the current SSL certificate path.
 *
 * This function returns the path where the SSL interface will
 * look for the root certificates used to verify a connection's
 * security.
 *
 * \return The current SSL certificate path.
 */
std::string const & tcp_bio_client_options::get_ssl_certificate_path() const
{
    return f_ssl_certificate_path;
}


/** \brief Set whether the SO_KEEPALIVE should be set.
 *
 * By default this option is turned ON meaning that all BIO_client have their
 * SO_KEEPALIVE turned on when created.
 *
 * You may turn this off if you are creating a socket for a very short
 * period of time, such as to send a fast REST command to a server.
 *
 * \attention
 * As per the TCP RFC, you should only use keepalive on a server, not a
 * client. (The client can quit any time and if it tries to access the
 * server and it fails, it can either quit or reconnect then.) That being
 * said, at times a server does not set the Keep-Alive and the client may
 * want to use it to maintain the connection when not much happens for
 * long durations.
 *
 * https://tools.ietf.org/html/rfc1122#page-101
 *
 * Some numbers about Keep-Alive:
 *
 * https://www.veritas.com/support/en_US/article.100028680
 *
 * For Linux (in seconds):
 *
 * \code
 * tcp_keepalive_time = 7200
 * tcp_keepalive_intvl = 75
 * tcp_keepalive_probes = 9
 * \endcode
 *
 * These can be access through the /proc file system:
 *
 * \code
 * /proc/sys/net/ipv4/tcp_keepalive_time
 * /proc/sys/net/ipv4/tcp_keepalive_intvl
 * /proc/sys/net/ipv4/tcp_keepalive_probes
 * \endcode
 *
 * See: http://tldp.org/HOWTO/TCP-Keepalive-HOWTO/usingkeepalive.html
 *
 * \warning
 * These numbers are used by all applications using TCP. Remember that
 * changing them will affect all your clients and servers.
 *
 * \param[in] keepalive  true if you want the SO_KEEP_ALIVE turned on.
 *
 * \sa get_keepalive()
 */
void tcp_bio_client_options::set_keepalive(bool keepalive)
{
    f_keepalive = keepalive;
}


/** \brief Retrieve the SO_KEEPALIVE flag.
 *
 * This function returns the current value of the SO_KEEPALIVE flag. By
 * default this is true.
 *
 * Note that this function returns the flag status in the options, not
 * a connected socket.
 *
 * \return The current status of the SO_KEEPALIVE flag (true or false).
 *
 * \sa set_keepalive()
 */
bool tcp_bio_client_options::get_keepalive() const
{
    return f_keepalive;
}


/** \brief Set the connection as blocking or non-blocking.
 *
 * By default a socket is blocking meaning that when you try to read data
 * from the socket, your process blocks until sufficient data is read.
 * However, for the most part, the eventdispatcher sockets are expected
 * to be non-blocking so this option is set to true by default and any
 * socket gets marked as non-blocking in their constructor.
 *
 * \note
 * The option is now handled at the lowest possible level.
 *
 * \warning
 * A socket cannot be set as blocking once it was made non-blocking.
 * At least in my experience, that never worked. For this reason this
 * value is used once on creation and you are not really given a way
 * to change the blocking/non-blocking setup after that.
 *
 * \param[in] non_blocking  Set to true to avoid blocking. This is the
 * default. If you want to create a blocking socket, make sure to call
 * this function with false.
 */
void tcp_bio_client_options::set_non_blocking(bool non_blocking)
{
    f_non_blocking = non_blocking;
}


/** \brief Retrieve the non-blocking flag status.
 *
 * This function returns the current status of the non-blocking flag.
 * Note that this is used on creation of a connection. After that, it
 * should not be changed.
 *
 * \return Whether the options says that the socket will be setup blocking
 * (false) or non-blocking (true).
 */
bool tcp_bio_client_options::get_non_blocking() const
{
    return f_non_blocking;
}


/** \brief Set whether the SNI should be included in the SSL request.
 *
 * Whenever SSL connects a server, it has the option to include the
 * Server Name Indication, which is the server hostname to which
 * are think you are connecting. That way the server can verify that
 * you indeed were sent to the right server.
 *
 * The default is set to true, however, if you create a bio_client
 * object using an IP address (opposed to the hostname) then no
 * SNI will be included unless you also call the set_host() function
 * to setup the host.
 *
 * In other words, you can use the IP address on the bio_client
 * constructor and the hostname in the options and you will still
 * be able to get the SNI setup as expected.
 *
 * \param[in] sni  true if you want the SNI to be included.
 *
 * \sa get_sni()
 * \sa set_host()
 */
void tcp_bio_client_options::set_sni(bool sni)
{
    f_sni = sni;
}


/** \brief Retrieve the SNI flag.
 *
 * This function returns the current value of the SNI flag. By
 * default this is true.
 *
 * Note that although the flag is true by default, the SSL request
 * may still not get to work if you don't include the host with
 * the set_host() and construct a bio_client object with an IP
 * address (opposed to a hostname.)
 *
 * \return The current status of the SNI (true or false).
 *
 * \sa set_sni()
 * \sa set_host()
 */
bool tcp_bio_client_options::get_sni() const
{
    return f_sni;
}


/** \brief Set the hostname.
 *
 * This function is used to setup the SNI hostname.
 *
 * The Server Name Indication is added to the SSL Hello message if
 * available (i.e. the host was specified here or the bio_client
 * constructor is called with the hostname and not an IP address.)
 *
 * If you construct the bio_client object with an IP address, you
 * can use this set_host() function to specify the hostname, but
 * you still need to make sure that both are a match.
 *
 * \param[in] host  The host being accessed.
 */
void tcp_bio_client_options::set_host(std::string const & host)
{
    f_host = host;
}


/** \brief Retrieve the hostname.
 *
 * This function is used to retrieve the hostname. This name has
 * priority over the \p addr parameter specified to the
 * bio_client constructor.
 *
 * By default this name is empty in which case the bio_client
 * constructor checks the \p addr parameter and if it is
 * a hostname (opposed to direct IP addresses) then it uses
 * that \p addr parameter instead.
 *
 * If you do not want the Server Name Indication in the SSL
 * request, you must call set_sni(false) so even if the
 * bio_client constructor is called with a hostname, the
 * SNI won't be included in the request.
 *
 * \return A reference string with the hostname.
 */
std::string const & tcp_bio_client_options::get_host() const
{
    return f_host;
}



/** \brief Call the bio_cleanup() function.
 *
 * This can be used in the main() function of your tests so that way the
 * coverage tests do not detect any memory leaks from the OpenSSL libraries.
 *
 * It automatically calls the bio_cleanup() function.
 *
 * Note that this is not necessary in your standard tools and services
 * since those can have memory still allocated at the time you leave your
 * application. For tests, though, we verify memory leaks (through the
 * sanitizer) and if such are discovered, the test fails.
 *
 * Here is an example one can use to implement such. Note that the order
 * is probably not important (i.e. it just needs to get initialized
 * at some point before you quit). The tests/catch_main.cpp of this
 * very project (eventdispatcher) makes use of this feature.
 *
 * \code
 * int main(...)
 * {
 *     ...
 *     bio_auto_cleanup bio_cleanup;
 *     ...
 * }
 * \endcode
 */
bio_auto_cleanup::~bio_auto_cleanup()
{
    detail::bio_cleanup();
}



} // namespace ed
// vim: ts=4 sw=4 et
