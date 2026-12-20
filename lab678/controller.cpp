#include "common.h"

#include <map>
#include <algorithm>
#include <poll.h>
#include <cerrno>

extern char** environ;

struct Node {
    int parent;
    pid_t pid;
};

struct Request {
    int id;
    string cmd;
    Clock::time_point deadline;
};

class Controller {
    int session = getpid();
    long long counter = 0;

    map<int, Node> nodes;
    map<long long, Request> pending;

    zmq::context_t ctx{1};
    zmq::socket_t socket{ctx, zmq::socket_type::router};

    vector<int> route(int id) {
        vector<int> path;

        while (id != -1) {
            path.push_back(id);
            id = nodes.at(id).parent;
        }

        reverse(path.begin(), path.end());
        return path;
    }

    bool sendRequest(long long req, int id,
                     const string& cmd) {
        vector<int> path = route(id);

        ostringstream out;
        out << req << " " << path.size() - 1;

        for (size_t i = 1; i < path.size(); i++)
            out << " " << path[i];

        out << " " << cmd;

        return sendTo(socket,
                      to_string(path[0]),
                      out.str());
    }

    void printResult(int id, const string& cmd,
                     const string& result) {
        if (result == "ERR") {
            cout << "Error:" << id
                 << ": Node is unavailable" << endl;
        } else if (result == "BAD") {
            cout << "Error:" << id
                 << ": Unknown command" << endl;
        } else if (result == "OK") {
            cout << "Ok:" << id << endl;
        } else if (result.rfind("OK ", 0) == 0) {
            cout << "Ok:" << id << ": "
                 << result.substr(3) << endl;
        }
    }

    void checkTimeouts() {
        auto now = Clock::now();

        for (auto it = pending.begin();
             it != pending.end();) {
            if (now >= it->second.deadline) {
                printResult(it->second.id,
                            it->second.cmd, "ERR");

                it = pending.erase(it);
            } else {
                ++it;
            }
        }
    }

    bool receive(long long& req, string& result,
                 int timeout) {
        zmq::pollitem_t item = {
            socket.handle(), 0, ZMQ_POLLIN, 0
        };

        zmq::poll(&item, 1,
                  chrono::milliseconds(timeout));

        if (!(item.revents & ZMQ_POLLIN))
            return false;

        string child = recvMsg(socket);
        string msg = recvMsg(socket);

        istringstream in(msg);

        if (!(in >> req))
            return false;

        getline(in >> ws, result);

        return true;
    }

    void handleAsync(long long req,
                     const string& result) {
        auto it = pending.find(req);

        if (it == pending.end())
            return;

        printResult(it->second.id,
                    it->second.cmd, result);

        pending.erase(it);
    }

    bool pingNode(int id, int timeout = 700) {
        long long req = ++counter;

        if (!sendRequest(req, id, "ping"))
            return false;

        auto deadline = Clock::now() +
                        chrono::milliseconds(timeout);

        while (Clock::now() < deadline) {
            long long received;
            string result;

            if (receive(received, result, 20)) {
                if (received == req)
                    return result == "OK";

                handleAsync(received, result);
            }

            checkTimeouts();
        }

        return false;
    }

    void collect(int id, vector<int>& ids) {
        for (auto& [child, node] : nodes) {
            if (node.parent == id)
                collect(child, ids);
        }

        ids.push_back(id);
    }

    void stopProcess(int id) {
        pid_t pid = nodes.at(id).pid;
        int status;

        pid_t result;

        do {
            result = waitpid(pid, &status, WNOHANG);
        } while (result == -1 && errno == EINTR);

        if (result == 0) {
            kill(pid, SIGKILL);

            while (waitpid(pid, &status, 0) == -1 &&
                   errno == EINTR) {
            }
        }

        removeSocket(session, id);
        nodes.erase(id);
    }

public:
    Controller() {
        configure(socket);

        socket.set(
            zmq::sockopt::router_mandatory, 1
        );

        socket.bind(address(session, -1));
    }

    void create(int id, int parent) {
        if (id == -1) {
            cout << "Error: Invalid id" << endl;
            return;
        }

        if (nodes.count(id)) {
            cout << "Error: Already exists" << endl;
            return;
        }

        if (parent != -1 && !nodes.count(parent)) {
            cout << "Error: Parent not found" << endl;
            return;
        }

        if (parent != -1 && !pingNode(parent)) {
            cout << "Error: Parent is unavailable"
                 << endl;
            return;
        }

        string a = to_string(id);
        string b = to_string(parent);
        string c = to_string(session);

        char program[] = "./worker";

        char* args[] = {
            program,
            a.data(),
            b.data(),
            c.data(),
            nullptr
        };

        pid_t pid;

        int result = posix_spawn(
            &pid, program, nullptr,
            nullptr, args, environ
        );

        if (result != 0) {
            cout << "Error: Cannot create process"
                 << endl;
            return;
        }

        nodes[id] = {parent, pid};

        bool ready = false;

        for (int i = 0; i < 30; i++) {
            if (pingNode(id, 100)) {
                ready = true;
                break;
            }

            usleep(50000);
        }

        if (!ready) {
            stopProcess(id);
            cout << "Error: Node failed to start"
                 << endl;
            return;
        }

        cout << "Ok: " << pid << endl;
    }

    void remove(int id) {
        if (!nodes.count(id)) {
            cout << "Error: Not found" << endl;
            return;
        }

        if (!pingNode(id)) {
            cout << "Error: Node is unavailable"
                 << endl;
            return;
        }

        vector<int> ids;
        collect(id, ids);

        for (int x : ids)
            stopProcess(x);

        cout << "Ok" << endl;
    }

    void exec(int id, const string& cmd) {
        if (!nodes.count(id)) {
            cout << "Error:" << id
                 << ": Not found" << endl;
            return;
        }

        if (cmd != "start" &&
            cmd != "stop" &&
            cmd != "time") {
            cout << "Error:" << id
                 << ": Unknown command" << endl;
            return;
        }

        long long req = ++counter;

        if (!sendRequest(req, id, cmd)) {
            printResult(id, cmd, "ERR");
            return;
        }

        pending[req] = {
            id,
            cmd,
            Clock::now() + chrono::milliseconds(1500)
        };
    }

    void ping(int id) {
        if (!nodes.count(id)) {
            cout << "Error: Not found" << endl;
            return;
        }

        cout << "Ok: " << (pingNode(id) ? 1 : 0)
             << endl;
    }

    void processMessages() {
        long long req;
        string result;

        while (receive(req, result, 0))
            handleAsync(req, result);

        checkTimeouts();
    }

    bool command(const string& line) {
        istringstream in(line);

        string cmd;
        int id, parent;

        if (!(in >> cmd))
            return true;

        if (cmd == "exit")
            return false;

        if (cmd == "create" && in >> id >> parent) {
            create(id, parent);
        } else if (cmd == "remove" && in >> id) {
            remove(id);
        } else if (cmd == "ping" && in >> id) {
            ping(id);
        } else if (cmd == "exec" && in >> id) {
            string sub;

            if (in >> sub)
                exec(id, sub);
            else
                cout << "Error: Invalid command" << endl;
        } else {
            cout << "Error: Invalid command" << endl;
        }

        return true;
    }

    ~Controller() {
        auto deadline = Clock::now() +
                        chrono::milliseconds(1600);

        while (!pending.empty() &&
               Clock::now() < deadline) {
            processMessages();
            usleep(10000);
        }

        vector<int> ids;
        collect(-1, ids);

        ids.pop_back();

        for (int id : ids)
            stopProcess(id);

        socket.close();
        removeSocket(session, -1);
    }
};

int main() {
    Controller controller;

    string buffer;
    bool running = true;

    while (running) {
        controller.processMessages();

        pollfd input = {
            STDIN_FILENO, POLLIN, 0
        };

        int result = poll(&input, 1, 20);

        if (result < 0) {
            if (errno == EINTR)
                continue;

            break;
        }

        if (input.revents & (POLLIN | POLLHUP)) {
            char data[4096];

            ssize_t n = read(
                STDIN_FILENO, data, sizeof(data)
            );

            if (n <= 0) {
                if (!buffer.empty())
                    controller.command(buffer);

                break;
            }

            buffer.append(data, n);

            size_t pos;

            while ((pos = buffer.find('\n'))
                   != string::npos) {
                string line = buffer.substr(0, pos);
                buffer.erase(0, pos + 1);

                running = controller.command(line);
                controller.processMessages();

                if (!running)
                    break;
            }
        }
    }

    return 0;
}