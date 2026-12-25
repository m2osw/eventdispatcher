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
 * \brief Low level TCP server implementation.
 *
 * This class is the low level TCP server implementation which supports
 * encrypted connections using TLS.
 */

// make sure we use OpenSSL with multi-thread support
//
#define OPENSSL_THREAD_DEFINES


// self
//
#include    "eventdispatcher/tcp_bio_server.h"

#include    "eventdispatcher/exception.h"
#include    "eventdispatcher/tcp_private.h"


// snaplogger
//
#include    <snaplogger/message.h>


// snapdev
//
#include    <snapdev/not_used.h>


// C++
//
#include    <algorithm>


// OpenSSL
//
#include    <openssl/ssl.h>


// C
//
#include    <fcntl.h>


// last include
//
#include    <snapdev/poison.h>




#ifndef OPENSSL_THREADS
#error "OPENSSL_THREADS is not defined. Snap! requires support for multiple threads in OpenSSL."
#endif

namespace ed
{


namespace detail
{



class tcp_bio_server_impl
{
public:
    tcp_bio_server_options      f_opts = tcp_bio_server_options();
    int                         f_max_connections = DEFAULT_MAX_CONNECTIONS;
    std::shared_ptr<SSL_CTX>    f_ssl_ctx = std::shared_ptr<SSL_CTX>();
    std::shared_ptr<BIO>        f_listen = std::shared_ptr<BIO>();
    bool                        f_keepalive = true;
    bool                        f_close_on_exec = false;
};



} // namespace detail


namespace
{



int tcp_bio_alpn_select(
      SSL * ssl
    , unsigned char const ** out
    , unsigned char * outlen
    , unsigned char const * in
    , unsigned int inlen
    , void * arg)
{
    snapdev::NOT_USED(ssl);

    detail::tcp_bio_server_impl const * impl(static_cast<detail::tcp_bio_server_impl const *>(arg));

    // get ALPN list if available
    //
    std::string const server_protocols(impl->f_opts.get_alpn_buffer());
    if(!server_protocols.empty()
    && SSL_select_next_proto(
              const_cast<unsigned char **>(out)
            , outlen
            , reinterpret_cast<unsigned char const *>(server_protocols.data())
            , server_protocols.length()
            , in
            , inlen) == OPENSSL_NPN_NEGOTIATED)
    {
        return SSL_TLSEXT_ERR_OK;
    }

    // no overlap; return SSL_TLSEXT_ERR_NOACK to allow server's default
    //
    return SSL_TLSEXT_ERR_NOACK;
}



} // no namespace



/** \class tcp_bio_server
 * \brief Create a BIO server, bind it, and listen for connections.
 *
 * This class is a server socket implementation used to listen for
 * connections that are to use TLS encryptions.
 *
 * The bind address must be available for the server initialization
 * to succeed.
 *
 * The BIO extension is from the OpenSSL library and it allows the server
 * to allow connections using SSL (TLS really now a day). The server
 * expects to be given information about a certificate and a private
 * key to function. You may also use the server in a non-secure manner
 * (without the TLS layer) so you do not need to implement two instances
 * of your server, one with tcp_bio_server and one with tcp_server.
 */




/** \brief Construct a tcp_bio_server object.
 *
 * The tcp_bio_server constructor initializes a BIO server and listens
 * for connections from the specified address and port.
 *
 * The \p certificate and \p private_key filenames are expected to point
 * to a PEM file (.pem extension) that include the encryption information.
 *
 * The certificate file may include a chain in which case the whole chain
 * will be taken in account.
 *
 * \param[in] address  The address and port defined in an addr object.
 * \param[in] max_connections  The number of connections to keep in the listen queue.
 * \param[in] reuse_addr  Whether to mark the socket with the SO_REUSEADDR flag.
 * \param[in] certificate  The server certificate filename (PEM).
 * \param[in] private_key  The server private key filename (PEM).
 * \param[in] mode  The mode used to create the listening socket.
 */
tcp_bio_server::tcp_bio_server(
          addr::addr const & address
        , tcp_bio_server_options const & opts)
                                    //, int max_connections
                                    //, bool reuse_addr
                                    //, std::string const & certificate
                                    //, std::string const & private_key
                                    //, mode_t mode);
    : f_impl(std::make_shared<detail::tcp_bio_server_impl>())
{
    f_impl->f_opts = opts;

    detail::bio_initialize();

    switch(f_impl->f_opts.get_mode())
    {
    case mode_t::MODE_ALWAYS_SECURE:
    case mode_t::MODE_SECURE:
        {
            // the following code is based on the example shown in the man page
            //
            //        man BIO_f_ssl
            //
            if(f_impl->f_opts.get_certificate().empty()
            || f_impl->f_opts.get_private_key().empty())
            {
                snaplogger::message msg(snaplogger::severity_t::SEVERITY_ERROR);
                msg << "with MODE_SECURE or MODE_ALWAYS_SECURE, you must specify certificate and private_key filenames.";
                throw initialization_error(msg.str());
            }

            f_impl->f_ssl_ctx.reset(SSL_CTX_new(SSLv23_server_method()), detail::ssl_ctx_deleter);
            if(!f_impl->f_ssl_ctx)
            {
                detail::bio_log_errors();
                throw initialization_error("failed creating an SSL_CTX server object.");
            }

            SSL_CTX_set_alpn_select_cb(f_impl->f_ssl_ctx.get(), tcp_bio_alpn_select, f_impl.get());

            SSL_CTX_set_cipher_list(f_impl->f_ssl_ctx.get(), "ALL");//"HIGH:!aNULL:!kRSA:!PSK:!SRP:!MD5:!RC4");

            // Assign the certificate to the SSL context
            //
            // TBD: we may want to use SSL_CTX_use_certificate_file() instead
            //      (i.e. not the "chained" version)
            //
            if(!SSL_CTX_use_certificate_chain_file(f_impl->f_ssl_ctx.get(), f_impl->f_opts.get_certificate().c_str()))
            {
                detail::bio_log_errors();
                throw initialization_error("failed initializing an SSL_CTX server object certificate.");
            }

            // Assign the private key to the SSL context
            //
            if(!SSL_CTX_use_PrivateKey_file(f_impl->f_ssl_ctx.get(), f_impl->f_opts.get_private_key().c_str(), SSL_FILETYPE_PEM))
            {
                detail::bio_log_errors();
                throw initialization_error("failed initializing an SSL_CTX server object private key.");
            }

            // Verify that the private key and certificate are a match
            //
            if(!SSL_CTX_check_private_key(f_impl->f_ssl_ctx.get()))
            {
                detail::bio_log_errors();
                throw initialization_error("failed an SSL_CTX server object private key check.");
            }

            // create a BIO connection with SSL
            //
            std::unique_ptr<BIO, void (*)(BIO *)> bio(BIO_new_ssl(f_impl->f_ssl_ctx.get(), 0), detail::bio_deleter);
            if(bio == nullptr)
            {
                detail::bio_log_errors();
                throw initialization_error("failed initializing a BIO server object");
            }

            // get the SSL pointer, which generally means that the BIO
            // allocate succeeded fully, so we can set auto-retry
            //
            SSL * ssl(nullptr);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
            BIO_get_ssl(bio.get(), &ssl);
#pragma GCC diagnostic pop
            if(ssl == nullptr)
            {
                // TBD: does this mean we would have a plain connection?
                detail::bio_log_errors();
                throw initialization_error("failed connecting BIO object with SSL_CTX object");
            }

            // allow automatic retries in case the connection somehow needs
            // an SSL renegotiation (maybe we should turn that off for cases
            // where we connect to a secure payment gateway?)
            //
            SSL_set_mode(ssl, SSL_MODE_AUTO_RETRY);

            // create a listening connection
            // use reset(), see SNAP-507
            //
            f_impl->f_listen.reset(BIO_new_accept(address.to_ipv4or6_string(addr::STRING_IP_BRACKET_ADDRESS | addr::STRING_IP_PORT).c_str()), detail::bio_deleter);
            if(f_impl->f_listen == nullptr)
            {
                detail::bio_log_errors();
                throw initialization_error("failed initializing a BIO server object");
            }

            int c(-1);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
            BIO_get_fd(f_impl->f_listen.get(), &c);
#pragma GCC diagnostic pop
            if(c < 0)
            {
                snaplogger::message msg(snaplogger::severity_t::SEVERITY_ERROR);
                msg << "secure: bind() failed to connect to "
                    << address;
                throw initialization_error(msg.str());
            }

            if(f_impl->f_opts.get_reuse_port())
            {
                int reuse_port(1);
                socklen_t const reuse_port_len(sizeof(reuse_port));
                if(setsockopt(c, SOL_SOCKET, SO_REUSEPORT, &reuse_port, reuse_port_len) != 0)
                {
                    SNAP_LOG_WARNING
                        << "an error occurred trying to mark server socket with SO_REUSEPORT."
                        << SNAP_LOG_SEND;
                }
            }

            BIO_set_bind_mode(f_impl->f_listen.get(), f_impl->f_opts.get_reuse_addr() ? BIO_BIND_REUSEADDR : BIO_BIND_NORMAL);

            // Attach the SSL bio to the listening BIO, this means whenever
            // a new connection is accepted, it automatically attaches it to
            // an SSL connection
            //
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
            BIO_set_accept_bios(f_impl->f_listen.get(), bio.get());
#pragma GCC diagnostic pop

            // WARNING: the listen object takes ownership of the `bio`
            //          pointer and thus we have to make sure that we
            //          do not keep it in our unique_ptr<>().
            //
            snapdev::NOT_USED(bio.release());

            // Actually call bind() and listen() on the socket
            //
            // I called BIO_do_accept() before, but this looks cleaner
            // (although both calls do the same thing)
            //
            int const r(BIO_do_connect(f_impl->f_listen.get()));
            if(r <= 0)
            {
                detail::bio_log_errors();
                throw initialization_error("failed initializing the secure BIO server socket to listen for client connections");
            }

            int const l(listen(c, f_impl->f_opts.get_max_connections()));
            if(l != 0)
            {
                int const e(errno);
                snaplogger::message msg(snaplogger::severity_t::SEVERITY_ERROR);
                msg << "failed listening to socket (errno: "
                    << e
                    << ", "
                    << strerror(e)
                    << ").";
                throw initialization_error(msg.str());
            }
            int error_code(ENOTCONN);
            socklen_t error_code_size = sizeof(error_code);
            int const g(getsockopt(c, SOL_SOCKET, SO_ERROR, reinterpret_cast<void *>(&error_code), &error_code_size));
            if(g != 0)
            {
                error_code = errno;
            }
            if(error_code != 0)
            {
                snaplogger::message msg(snaplogger::severity_t::SEVERITY_ERROR);
                msg << "secure: bind() failed to connect to "
                    << address
                    << " and reported error #"
                    << error_code
                    << ", "
                    << strerror(error_code);
                throw initialization_error(msg.str());
            }

            // secure connection ready
        }
        break;

    case mode_t::MODE_PLAIN:
        {
            std::string const addr_str(address.to_ipv4or6_string(addr::STRING_IP_BRACKET_ADDRESS | addr::STRING_IP_PORT));
            f_impl->f_listen.reset(BIO_new_accept(addr_str.c_str()), detail::bio_deleter);
            if(f_impl->f_listen == nullptr)
            {
                detail::bio_log_errors();
                throw initialization_error("failed initializing a BIO server object");
            }

            int c(-1);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
            BIO_get_fd(f_impl->f_listen.get(), &c);
#pragma GCC diagnostic pop
            if(c < 0)
            {
                snaplogger::message msg(snaplogger::severity_t::SEVERITY_ERROR);
                msg << "plain: bind() failed to connect to "
                    << address
                    << '.';
                throw initialization_error(msg.str());
            }

            if(f_impl->f_opts.get_reuse_port())
            {
                int reuse_port(1);
                socklen_t const reuse_port_len(sizeof(reuse_port));
                if(setsockopt(c, SOL_SOCKET, SO_REUSEPORT, &reuse_port, reuse_port_len) != 0)
                {
                    SNAP_LOG_WARNING
                        << "an error occurred trying to mark server socket with SO_REUSEPORT."
                        << SNAP_LOG_SEND;
                }
            }

            BIO_set_bind_mode(f_impl->f_listen.get(), f_impl->f_opts.get_reuse_addr() ? BIO_BIND_REUSEADDR : BIO_BIND_NORMAL);

            // Call bind() and listen() on the socket
            //
            // I called BIO_do_accept() before, but this looks cleaner
            // (although both calls do the same thing)
            //
            int const r(BIO_do_connect(f_impl->f_listen.get()));
            if(r <= 0)
            {
                detail::bio_log_errors();
                throw initialization_error(
                    "failed initializing the plain BIO server socket to listen for client connections ("
                    + addr_str
                    + ").");
            }

            int const l(listen(c, f_impl->f_opts.get_max_connections()));
            if(l != 0)
            {
                int const e(errno);
                snaplogger::message msg(snaplogger::severity_t::SEVERITY_ERROR);
                msg << "plain: failed listening to socket (errno: "
                    << e
                    << ", "
                    << strerror(e)
                    << ").";
                throw initialization_error(msg.str());
            }
            int error_code(ENOTCONN);
            socklen_t error_code_size = sizeof(error_code);
            int const g(getsockopt(c, SOL_SOCKET, SO_ERROR, reinterpret_cast<void *>(&error_code), &error_code_size));
            if(g != 0)
            {
                error_code = errno;
            }
            if(error_code != 0)
            {
                std::stringstream ss;
                ss << "plain: bind() failed to connect to "
                   << address
                   << " and reported error #"
                   << error_code
                   << ", "
                   << strerror(error_code);
                throw initialization_error(ss.str());
            }
        }
        break;

    }
}


/** \brief Clean up the TCP Bio Server object.
 *
 * This function cleans up the object on destruction.
 */
tcp_bio_server::~tcp_bio_server()
{
}


/** \brief Get the IP address bound to this TCP server.
 *
 * This function retrieves the IP address used to bound this TCP server.
 *
 * The server listens on an IP address that was bound to it in the
 * constructor. If the socket is still open, then this function returns
 * that IP address. If the socket was called, then the functions returns
 * the default IP address (:: or 0.0.0.0).
 *
 * If you allow the default IP address (:: or 0.0.0.0) to be used on this
 * socket and this function returns that address, you want to also check
 * that get_socket() does not return -1 to make sure that the returned
 * address represents a valid address.
 *
 * \return The IP address bound to this server.
 */
addr::addr tcp_bio_server::get_address() const
{
    addr::addr a;
    int const s(get_socket());
    if(s >= 0)
    {
        a.set_from_socket(s, false);
    }
    return a;
}


/** \brief Return the current status of the keepalive flag.
 *
 * This function returns the current status of the keepalive flag. This
 * flag is set to true by default (in the constructor.) It can be
 * changed with the set_keepalive() function.
 *
 * The flag is used to mark new connections with the SO_KEEPALIVE flag.
 * This is used whenever a service may take a little to long to answer
 * and avoid losing the TCP connection before the answer is sent to
 * the client.
 *
 * \warning
 * It is very likely that the BIO interface forces the keepalive flag
 * automatically so even if false here, it is very likely that your
 * connection will either way be marked as keepalive.
 *
 * \return The current status of the keepalive flag.
 */
bool tcp_bio_server::get_keepalive() const
{
    return f_impl->f_keepalive;
}


/** \brief Set the keepalive flag.
 *
 * This function sets the keepalive flag to either true (i.e. mark connection
 * sockets with the SO_KEEPALIVE flag) or false. The default is true (as set
 * in the constructor,) because in most cases this is a feature people want.
 *
 * \warning
 * The keepalive flag is likely force within the BIO interface, so setting it
 * to true here (which is the default anyway) probably has no real effect
 * (i.e. the fact is set a second time).
 *
 * \param[in] yes  Whether to keep new connections alive even when no traffic
 * goes through.
 */
void tcp_bio_server::set_keepalive(bool yes)
{
    f_impl->f_keepalive = yes;
}


/** \brief Return the current status of the close_on_exec flag.
 *
 * This function returns the current status of the close_on_exec flag. This
 * flag is set to false by default (in the constructor.) It can be
 * changed with the set_close_on_exec() function.
 *
 * The flag is used to atomically mark new connections with the FD_CLOEXEC
 * flag. This prevents child processes from inheriting the socket (i.e. if
 * you use the system() function, for example, that process would inherit
 * your socket).
 *
 * \return The current status of the close_on_exec flag.
 */
bool tcp_bio_server::get_close_on_exec() const
{
    return f_impl->f_close_on_exec;
}


/** \brief Set the close_on_exec flag.
 *
 * This function sets the close_on_exec flag to either true (i.e. mark connection
 * sockets with the FD_CLOEXEC flag) or false. The default is false (as set
 * in the constructor,) because in our legacy code, the flag is not expected
 * to be set.
 *
 * \note
 * When set to true, the FD_CLOEXEC is also set on the listening socket so
 * the child can't snatch connections from under our feet.
 *
 * \warning
 * This is not thread safe. The BIO_do_accept() implementation uses the
 * accept() function which then returns and we set the FD_CLOEXEC flag
 * on the socket. This means it's not secure if you use exec() in a
 * separate thread (i.e. it may share the socket anyway unless your accept
 * is protected from such things). If you need to have a separate process,
 * look into using a fork() instead of force close the sockets in the
 * child process.
 *
 * \param[in] yes  Whether to close on exec() or not.
 */
void tcp_bio_server::set_close_on_exec(bool yes)
{
    f_impl->f_close_on_exec = yes;

    if(yes)
    {
        // retrieve the socket (we do not yet have a bio_client object
        // so we cannot call a get_socket() function...)
        //
        int socket(-1);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
        BIO_get_fd(f_impl->f_listen.get(), &socket);
#pragma GCC diagnostic pop
        if(socket >= 0)
        {
            // if this call fails, we ignore the error, but still log the event
            //
            if(fcntl(socket, F_SETFD, FD_CLOEXEC) != 0)
            {
                int const e(errno);
                SNAP_LOG_WARNING
                    << "tcp_bio_server::set_close_on_exec(): an error occurred trying"
                       " to mark accepted socket with FD_CLOEXEC ("
                    << e
                    << ", "
                    << strerror(e)
                    << ")."
                    << SNAP_LOG_SEND;
            }
        }
    }
}


/** \brief Tell you whether the server uses a secure BIO or not.
 *
 * This function checks whether the BIO is using encryption (true)
 * or is a plain connection (false).
 *
 * \return true if the BIO was created in secure mode.
 */
bool tcp_bio_server::is_secure() const
{
    return f_impl->f_ssl_ctx != nullptr;
}


/** \brief Get the listening socket.
 *
 * This function returns the file descriptor of the listening socket.
 * By default the socket is in blocking mode.
 *
 * \return The listening socket file descriptor.
 */
int tcp_bio_server::get_socket() const
{
    if(f_impl->f_listen)
    {
        int c(-1);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
        BIO_get_fd(f_impl->f_listen.get(), &c);
#pragma GCC diagnostic pop
        return c;
    }

    return -1;
}


/** \brief Retrieve one new connection.
 *
 * This function waits until a new connection arrives and returns a
 * new bio_client object for each new connection.
 *
 * If the socket is made non-blocking then the function may return without
 * a bio_client object (i.e. a null pointer instead.)
 *
 * \exception runtime_error
 * If the accept() fails returning a new valid client connection, then
 * this error is raised.
 *
 * \return A shared pointer to a newly allocated bio_client object.
 */
tcp_bio_client::pointer_t tcp_bio_server::accept()
{
    // TBD: does one call to BIO_do_accept() accept at most one connection
    //      at a time or could it be that 'r' will be set to 2, 3, 4...
    //      as more connections get accepted?
    //
    int const r(BIO_do_accept(f_impl->f_listen.get()));
    if(r <= 0)
    {
        // TBD: should we instead return an empty shared pointer in this case?
        //
        detail::bio_log_errors();
        throw runtime_error("failed accepting a new BIO client");
    }

    // retrieve the new connection by "popping it"
    //
    std::shared_ptr<BIO> bio; // use reset(), see SNAP-507
    bio.reset(BIO_pop(f_impl->f_listen.get()), detail::bio_deleter);
    if(bio == nullptr)
    {
        detail::bio_log_errors();
        throw runtime_error("failed retrieving the accepted BIO");
    }

    // mark the new connection with the SO_KEEPALIVE flag
    //
    // note that it is likely that the BIO implementation already does that
    // automatically once the accept() succeeded.
    //
    if(f_impl->f_keepalive)
    {
        // retrieve the socket (we do not yet have a bio_client object
        // so we cannot call a get_socket() function...)
        //
        int socket(-1);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
        BIO_get_fd(bio.get(), &socket);
#pragma GCC diagnostic pop
        if(socket >= 0)
        {
            // if this call fails, we ignore the error, but still log the event
            //
            int keep_alive(1);
            socklen_t const keep_alive_len(sizeof(keep_alive));
            if(setsockopt(socket, SOL_SOCKET, SO_KEEPALIVE, &keep_alive, keep_alive_len) != 0)
            {
                SNAP_LOG_WARNING
                    << "tcp_bio_server::accept(): an error occurred trying"
                       " to mark accepted socket with SO_KEEPALIVE."
                    << SNAP_LOG_SEND;
            }
        }
    }

    // force a close on exec() to avoid sharing the socket in child processes
    if(f_impl->f_close_on_exec)
    {
        // retrieve the socket (we do not yet have a bio_client object
        // so we cannot call a get_socket() function...)
        //
        int socket(-1);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
        BIO_get_fd(bio.get(), &socket);
#pragma GCC diagnostic pop
        if(socket >= 0)
        {
            // if this call fails, we ignore the error, but still log the event
            //
            if(fcntl(socket, F_SETFD, FD_CLOEXEC) != 0)
            {
                SNAP_LOG_WARNING
                    << "tcp_bio_server::accept(): an error occurred trying"
                       " to mark accepted socket with FD_CLOEXEC."
                    << SNAP_LOG_SEND;
            }
        }
    }

    // tcp_bio_client is private so we can't use the std::make_shared<>
    //
    tcp_bio_client::pointer_t client(new tcp_bio_client);

    client->f_impl->f_bio = bio;

    // define that client computer's address (otherwise it remains at "default")
    {
        int const socket(client->get_socket());
        if(socket >= 0)
        {
            client->f_address.set_from_socket(socket, false);
        }
    }

    // TODO: somehow this does not seem to give us any information
    //       about the cipher and other details...
    //
    //       this is because it is (way) too early, we did not even
    //       receive the HELLO yet!
    //
    SSL * ssl(nullptr);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
    BIO_get_ssl(bio.get(), &ssl);
#pragma GCC diagnostic pop
    if(ssl != nullptr)
    {
        char const * cipher_name(SSL_get_cipher(ssl));
        int cipher_bits(0);
        SSL_get_cipher_bits(ssl, &cipher_bits);
        SNAP_LOG_DEBUG
            << "accepted BIO client with SSL cipher \""
            << cipher_name
            << "\" representing "
            << cipher_bits
            << " bits of encryption."
            << SNAP_LOG_SEND;
    }

    unsigned char const * alpn(nullptr);
    unsigned int alpn_len(0);
    SSL_get0_alpn_selected(ssl, &alpn, &alpn_len);
    if(alpn != nullptr)
    {
        client->f_alpn = std::string(reinterpret_cast<char const *>(alpn), alpn_len);

        SNAP_LOG_DEBUG
            << "client sent a matching ALPN code: \""
            << client->f_alpn
            << "\"."
            << SNAP_LOG_SEND;
    }
    else
    {
        client->f_alpn = f_impl->f_opts.get_default_alpn();
    }

    return client;
}



} // namespace ed
// vim: ts=4 sw=4 et
