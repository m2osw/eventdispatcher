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
 * \brief A permanent TCP connection.
 *
 * The permanent TCP connection is used to keep the client connected
 * "forever".
 *
 * The main class is actually just a timer. It creates a TCP connection
 * as a sub-object and tries to connect to a server. If the connection
 * fails, the timer is used to try again a little later. If the
 * connection succeeds for a while and then dies, the timer is restarted
 * and a new connection is restarted while we process the timeout.
 */

// self
//
#include    <eventdispatcher/connection_with_send_message.h>
#include    <eventdispatcher/dispatcher_support.h>
#include    <eventdispatcher/pause_durations.h>
#include    <eventdispatcher/tcp_bio_client.h>
#include    <eventdispatcher/timer.h>


// libaddr
//
#include    <libaddr/addr_range.h>



namespace ed
{


namespace detail
{
class tcp_client_permanent_message_connection_impl;
} // namespace detail




class tcp_client_permanent_message_connection
    : public timer
    , public dispatcher_support
    , public connection_with_send_message
{
public:
    typedef std::shared_ptr<tcp_client_permanent_message_connection>    pointer_t;

                                tcp_client_permanent_message_connection(
                                          addr::addr const & address
                                        , tcp_bio_client_options const & opts = tcp_bio_client_options()
                                        , std::size_t input_buffer_size = 1024
                                        , pause_durations const & durations = DEFAULT_PAUSE_BEFORE_RECONNECTING
                                        , bool const use_thread = true
                                        , std::string const & service_name = std::string());
                                tcp_client_permanent_message_connection(
                                          addr::addr::vector_t const & addresses
                                        , tcp_bio_client_options const & opts = tcp_bio_client_options()
                                        , std::size_t input_buffer_size = 1024
                                        , pause_durations const & durations = DEFAULT_PAUSE_BEFORE_RECONNECTING
                                        , bool const use_thread = true
                                        , std::string const & service_name = std::string());
                                tcp_client_permanent_message_connection(
                                          addr::addr_range::vector_t const & address_ranges
                                        , tcp_bio_client_options const & opts = tcp_bio_client_options()
                                        , std::size_t input_buffer_size = 1024
                                        , pause_durations const & durations = DEFAULT_PAUSE_BEFORE_RECONNECTING
                                        , bool const use_thread = true
                                        , std::string const & service_name = std::string());
    virtual                     ~tcp_client_permanent_message_connection() override;

    bool                        is_connected() const;
    void                        disconnect();
    void                        mark_done();
    void                        mark_done(bool messenger);
    addr::addr                  get_client_address() const;

    // connection_with_send_message implementation
    //
    virtual bool                send_message(message & msg, bool cache = false) override;

    // connection implementation
    //
    virtual void                process_timeout() override;
    virtual void                process_error() override;
    virtual void                process_hup() override;
    virtual void                process_invalid() override;
    virtual void                connection_removed() override;

    // new callbacks
    //
    virtual void                process_connection_failed(std::string const & error_message);
    virtual void                process_connected();

private:
    std::shared_ptr<detail::tcp_client_permanent_message_connection_impl>
                                f_impl = std::shared_ptr<detail::tcp_client_permanent_message_connection_impl>();
    pause_durations             f_pause_durations = pause_durations(0);
    bool const                  f_use_thread = true;
};



} // namespace ed
// vim: ts=4 sw=4 et
