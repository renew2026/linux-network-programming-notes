
#include <iostream>
#include <exception>

#include "new_server.h"

int main()
{
    try
    {
        Server server(8080);

        if (!server.start())
        {
            std::cerr << "Server start failed\n";
            return 1;
        }

        std::cout << "Server is running on port 8080...\n";
        server.eventLoop();
    }
    catch (const std::exception &e)
    {
        std::cerr << "Server exception: "
                  << e.what() << '\n';
        return 1;
    }

    return 0;
}
