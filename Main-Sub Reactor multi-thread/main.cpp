
#include "MainReactor.h"

#include <iostream>
#include <cstdlib>

int main(int argc, char *argv[])
{
    int port = 8080;
    size_t reactor_count = 16;

    if (argc >= 2)
        port = std::atoi(argv[1]);

    if (argc >= 3)
        reactor_count = std::atoi(argv[2]);

    if (reactor_count == 0)
    {
        std::cerr << "reactor_count must be greater than 0\n";
        return 1;
    }

    MainReactor server(port, reactor_count);

    if (!server.start())
    {
        std::cerr << "Server start failed\n";
        return 1;
    }

    std::cout << "Server started on port " << port
              << " with " << reactor_count
              << " SubReactors\n";

    server.eventloop();

    std::cout << "Server stopped\n";
    return 0;
}
