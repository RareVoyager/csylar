#include "http/ws_server.h"
#include "logger.h"

auto g_logger = RARE_LOG_ROOT();
void run() {
    using namespace rare;
    rare::http::WSServer::ptr server(new rare::http::WSServer);
    rare::Address::ptr addr = rare::Address::LookupAnyIPAddress("0.0.0.0:8020");
    if (!addr) {
        RARE_LOG_ERROR(g_logger) << "get address error";
        return;
    }
    auto fun = [](http::HttpRequest::ptr header, http::WSFrameMessage::ptr msg, http::WSSession::ptr session) {
        session->sendMessage(msg);
        return 0;
    };
    server->getWSServletDispatch()->addServlet("/rare", fun);
    while (!server->bind(addr)) {
        RARE_LOG_ERROR(g_logger) << "bind " << *addr << " fail";
        sleep(1);
    }
    server->start();
}

int main(int argc, char** argv) {
    rare::IOManager iom(2);
    iom.schedule(run);
    return 0;
}