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
#pragma once

/** \file
 * \brief Options used to create a TCP client object with TLS.
 *
 * This class is used to define details of what the TCP client needs to
 * do to create a valid TLS connection with a server.
 *
 * The options include two important parameters:
 *
 * * Host -- the host used to verify the certificate
 * * SNI -- whether to include the Server Name In the SSL Hello message
 */

// make sure we use OpenSSL with multi-thread support
// (TODO: move to .cpp once we have the SSL flags worked on!)
#define OPENSSL_THREAD_DEFINES


// self
//
#include    <eventdispatcher/utils.h>


// advgetopt
//
#include    <advgetopt/utils.h>


// C++
//
#include    <cstdint>
#include    <string>


// OpenSSL
//
// TODO: create our own set of flags to avoid this header in the .h
#include    <openssl/ssl.h>



namespace ed
{



class tcp_bio_options_base
{
public:
    void                        set_mode(mode_t mode);
    mode_t                      get_mode() const;

    void                        add_alpn(std::string const & protocol, bool mark_as_default = false);
    void                        clear_alpn();
    advgetopt::string_list_t const &
                                get_alpn() const;
    std::string                 get_alpn_buffer() const;
    std::string const &         get_default_alpn() const;

private:
    mode_t                      f_mode = mode_t::MODE_PLAIN;
    advgetopt::string_list_t    f_alpn = advgetopt::string_list_t();
    std::string                 f_default_alpn = std::string();
};



class tcp_bio_server_options
    : public tcp_bio_options_base
{
public:
    void                        set_max_connections(int max);
    int                         get_max_connections() const;

    void                        set_reuse_addr(bool reuse_addr = true);
    bool                        get_reuse_addr() const;

    void                        set_reuse_port(bool reuse_port = true);
    bool                        get_reuse_port() const;

    void                        set_certificate(std::string const & certificate);
    std::string const &         get_certificate() const;
    void                        set_private_key(std::string const & private_key);
    std::string const &         get_private_key() const;

private:
    int                         f_max_connections = DEFAULT_MAX_CONNECTIONS;
    bool                        f_reuse_addr = false;
    bool                        f_reuse_port = false;
    std::string                 f_certificate = std::string();
    std::string                 f_private_key = std::string();
};



typedef std::uint32_t           ssl_options_t;
typedef size_t                  verification_depth_t;

constexpr verification_depth_t  MAX_VERIFICATION_DEPTH = 100;
constexpr ssl_options_t         DEFAULT_SSL_OPTIONS = SSL_OP_NO_SSLv2
                                                    | SSL_OP_NO_SSLv3
                                                    | SSL_OP_NO_TLSv1
                                                    | SSL_OP_NO_COMPRESSION;

class tcp_bio_client_options
    : public tcp_bio_options_base
{
public:
    void                        set_verification_depth(verification_depth_t depth);
    verification_depth_t        get_verification_depth() const;

    void                        set_ssl_options(ssl_options_t ssl_options);
    ssl_options_t               get_ssl_options() const;

    void                        set_ssl_certificate_path(std::string const path);
    std::string const &         get_ssl_certificate_path() const;

    void                        set_keepalive(bool keepalive = true);
    bool                        get_keepalive() const;

    void                        set_non_blocking(bool non_blocking);
    bool                        get_non_blocking() const;

    void                        set_sni(bool sni = true);
    bool                        get_sni() const;

    void                        set_host(std::string const & host);
    std::string const &         get_host() const;

private:
    verification_depth_t        f_verification_depth = 4;
    ssl_options_t               f_ssl_options = DEFAULT_SSL_OPTIONS;
    std::string                 f_ssl_certificate_path = std::string("/etc/ssl/certs");
    bool                        f_keepalive = true;
    bool                        f_non_blocking = true;
    bool                        f_sni = true;
    std::string                 f_host = std::string();
};



class bio_auto_cleanup
{
public:
    ~bio_auto_cleanup();
};



} // namespace ed
// vim: ts=4 sw=4 et
