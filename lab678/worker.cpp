#include "common.h"

class Timer {
    bool running = false;
    long long total = 0;
    Clock::time_point begin;

public:
    void start() {
        if (!running) {
            begin = Clock::now();
            running = true;
        }
    }

    void stop() {
        if (running) {
            total += chrono::duration_cast<
                chrono::milliseconds
            >(Clock::now() - begin).count();

            running = false;
        }
    }

    long long time() {
        if (!running)
            return total;

        return total + chrono::duration_cast<
            chrono::milliseconds
        >(Clock::now() - begin).count();
    }
};

int main(int argc, char* argv[]) {
    if (argc != 4)
        return 1;

    int id = stoi(argv[1]);
    int parent = stoi(argv[2]);
    int session = stoi(argv[3]);

    zmq::context_t ctx(1);

    zmq::socket_t up(ctx, zmq::socket_type::dealer);
    zmq::socket_t down(ctx, zmq::socket_type::router);

    configure(up);
    configure(down);

    up.set(zmq::sockopt::routing_id, to_string(id));
    down.set(zmq::sockopt::router_mandatory, 1);

    down.bind(address(session, id));
    up.connect(address(session, parent));

    Timer timer;

    while (true) {
        zmq::pollitem_t items[] = {
            {up.handle(), 0, ZMQ_POLLIN, 0},
            {down.handle(), 0, ZMQ_POLLIN, 0}
        };

        zmq::poll(items, 2, chrono::milliseconds(100));

        if (items[0].revents & ZMQ_POLLIN) {
            string msg = recvMsg(up);
            istringstream in(msg);

            long long req;
            int n;

            if (!(in >> req >> n) || n < 0)
                continue;

            vector<int> path(n);

            for (int& x : path)
                in >> x;

            string cmd;
            in >> cmd;

            if (!path.empty()) {
                ostringstream out;

                out << req << " " << n - 1;

                for (int i = 1; i < n; i++)
                    out << " " << path[i];

                out << " " << cmd;

                if (!sendTo(down,
                            to_string(path[0]),
                            out.str())) {
                    sendMsg(up,
                        to_string(req) + " ERR");
                }

                continue;
            }

            string result = "OK";

            if (cmd == "ping") {
                result = "OK";
            } else if (cmd == "start") {
                timer.start();
            } else if (cmd == "stop") {
                timer.stop();
            } else if (cmd == "time") {
                result += " " + to_string(timer.time());
            } else {
                result = "BAD";
            }

            sendMsg(up, to_string(req) + " " + result);
        }

        if (items[1].revents & ZMQ_POLLIN) {
            string child = recvMsg(down);
            string msg = recvMsg(down);

            sendMsg(up, msg);
        }
    }

    return 0;
}