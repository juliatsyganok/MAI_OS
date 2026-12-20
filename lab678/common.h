#pragma once

#include <zmq.hpp>
#include <string>
#include <vector>
#include <chrono>
#include <sstream>
#include <iostream>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <spawn.h>

using namespace std;

using Clock = chrono::steady_clock;

inline string address(int session, int id) {
    return "ipc:///tmp/lab678_" +
           to_string(session) + "_" +
           to_string(id) + ".sock";
}

inline void configure(zmq::socket_t& socket) {
    socket.set(zmq::sockopt::linger, 0);
    socket.set(zmq::sockopt::sndtimeo, 0);
}

inline bool sendMsg(zmq::socket_t& socket,
                    const string& msg) {
    return socket.send(
        zmq::buffer(msg),
        zmq::send_flags::none
    ).has_value();
}

inline string recvMsg(zmq::socket_t& socket) {
    zmq::message_t msg;

    if (!socket.recv(msg, zmq::recv_flags::none))
        return "";

    return msg.to_string();
}

inline bool sendTo(zmq::socket_t& socket,
                   const string& id,
                   const string& msg) {
    try {
        if (!socket.send(
                zmq::buffer(id),
                zmq::send_flags::sndmore))
            return false;

        return sendMsg(socket, msg);
    } catch (const zmq::error_t&) {
        return false;
    }
}

inline void removeSocket(int session, int id) {
    string path = address(session, id).substr(6);
    unlink(path.c_str());
}