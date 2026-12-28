#include "renderthread.h"
#include "utils/engineloop.h"
#include <sgct/sgct.h>
#include <GLFW/glfw3.h>

RenderThread::RenderThread(QObject *parent)
    : QThread(parent) {
}

RenderThread::~RenderThread() {
    mutex.lock();
    abort = true;
    condition.wakeOne();
    mutex.unlock();

    wait();
}

void RenderThread::render() {
    QMutexLocker locker(&mutex);

    // variables
    if (!isRunning()) {
        start();
    } else {
        restart = true;
        condition.wakeOne();
    }
}

void RenderThread::terminate() {
    mutex.lock();
    sgct::Log::Info("Terminate rendering");
    sgct::Engine::instance().terminate();
    mutex.unlock();
}

void RenderThread::run() {
    mutex.lock();
    if (abort) {
        mutex.unlock();
        return;
    }
    sgct::Log::Info("Starting rendering");
    mutex.unlock();

    // Engine::create made SGCT's shared context current on the main thread, and SGCT caches
    // that in a process-wide variable, so Engine::exec's makeSharedContextCurrent() skips the
    // bind on this thread. Bind it here; Application::run released it on the main thread before
    // starting this thread. Without this, GLX (Linux) crashes on the first GL call.
    const auto &windows = sgct::ClusterManager::instance().thisNode().windows();
    if (!windows.empty() && windows.front()->windowHandle())
        glfwMakeContextCurrent(windows.front()->windowHandle());

    runEngineLoop();

    mutex.lock();
    sgct::Log::Info("Finished rendering");
    sgct::Engine::destroy();
    mutex.unlock();
}
