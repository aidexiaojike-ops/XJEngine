#include "XJApplication.h"
#include "Edit/SpdlogDebug.h"

#include <Windows.h>
#include <filesystem>
#include <string>
#include <string_view>

namespace XJ
{

    XJApplication::XJApplication() = default;
    XJApplication::~XJApplication() = default;

    void XJApplication::Start(int argc, char** argv)
    {
        mStopped = false;

        std::error_code launchDirectoryError;
        mLaunchWorkingDirectory = std::filesystem::current_path(launchDirectoryError);
        if (launchDirectoryError)
            mLaunchWorkingDirectory.clear();

        // 先解析命令行（--project），再据此确定工作目录，
        // 让所有 Resource/... 相对路径都解析到正确的项目根。
        ParseArgs(argc, argv);
        ConfigureWorkingDirectory();

        // 在这里可以添加应用程序启动时的初始化代码
        mSpdlogDebug = std::make_unique<SpdlogDebug>();//创建日志对象
        spdlog::info("应用程序启动");

        OnConfiguration(&mAppSettings);

        mWindow = std::make_unique<XJGlfwWindow>(mAppSettings.windowWidth, mAppSettings.windowHeight, mAppSettings.title);
        mInput.SetWindow(mWindow.get());

        mRenderContext = std::make_unique<XJRenderContext>(mWindow.get());
        // 场景由各自的宿主创建，主循环不预设编辑场景。
        OnInit();

        mStartTimePoint = std::chrono::steady_clock::now();//记录程序开始时间点
    }

    void XJApplication::Stop()
    {
        if (mStopped)
            return;

        mStopped = true;

        // 在这里可以添加应用程序停止时的清理代码
        spdlog::info("应用程序停止");

        try
        {
            OnDestroy();
        }
        catch (const std::exception& e)
        {
            spdlog::error("OnDestroy failed during shutdown: {}", e.what());
        }
        catch (...)
        {
            spdlog::error("OnDestroy failed during shutdown with an unknown exception.");
        }

        // 用户资源释放后，再销毁渲染上下文和窗口。
        mRenderContext.reset();
        mInput.SetWindow(nullptr);
        mWindow.reset();
    }

    void XJApplication::MainLoop()
    {
        mLastTimePoint = std::chrono::steady_clock::now();//记录上次更新时间点
        // 在这里可以添加应用程序的主循环代码
        spdlog::info("进入主循环");
        while (!mWindow->ShouldClose()) 
        {
            const auto statisticsFrameStart = std::chrono::steady_clock::now();

            mWindow->PollEvents();

            float deltaTime = std::chrono::duration<float>(std::chrono::steady_clock::now() - mLastTimePoint).count();
            mLastTimePoint = std::chrono::steady_clock::now();//记录上次更新时间点
            mFrameIndex++;

            // 每帧轮询输入状态，供运行时系统在 OnUpdate/OnFixedUpdate 中查询。
            mInput.Update(deltaTime);

            mRenderContext->SetFrameInfo(mFrameIndex, XJGetStartTimeSecond());
            OnBeginFrame();
            if (!bPaused)
                OnUpdate(deltaTime);
            OnEndFrame();
            OnRender();

            mCompletedFrameStatistics = {mFrameIndex, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - statisticsFrameStart).count()};
        }
        spdlog::info("退出主循环");
    } 

    void XJApplication::ConfigureWorkingDirectory()
    {
        // 优先使用 --project 指定的项目根；否则退回 exe 所在目录。
        std::filesystem::path targetDir;
        if (!mProjectPath.empty())
        {
            targetDir = mProjectPath;
        }
        else
        {
            char exePath[MAX_PATH] = {};
            const DWORD length = GetModuleFileNameA(nullptr, exePath, MAX_PATH);

            if (length == 0 || length >= MAX_PATH)
            {
                spdlog::error("Failed to resolve executable path; current working directory is unchanged.");
                return;
            }

            targetDir = std::filesystem::path(exePath).parent_path();
            if (targetDir.empty())
            {
                spdlog::error("Failed to resolve executable directory; current working directory is unchanged.");
                return;
            }
        }

        std::error_code ec;
        std::filesystem::current_path(targetDir, ec);
        if (ec)
        {
            spdlog::error(
                "Failed to set working directory to '{}': {}",
                targetDir.string(),
                ec.message());
            return;
        }

        spdlog::debug("Working directory set to '{}'", targetDir.string());
    }

    void XJApplication::ParseArgs(int argc, char** argv)
    {
        for (int i = 1; i < argc; ++i)
        {
            const std::string arg = argv[i];

            if (arg == "--project" && i + 1 < argc)
            {
                mProjectPath = argv[++i];
                if (mProjectPath.is_relative() && !mLaunchWorkingDirectory.empty())
                    mProjectPath = mLaunchWorkingDirectory / mProjectPath;
                mProjectPath = mProjectPath.lexically_normal();
                continue;
            }

            constexpr std::string_view kPrefix = "--project=";
            if (arg.rfind(kPrefix, 0) == 0)
            {
                mProjectPath = arg.substr(kPrefix.size());
                if (mProjectPath.is_relative() && !mLaunchWorkingDirectory.empty())
                    mProjectPath = mLaunchWorkingDirectory / mProjectPath;
                mProjectPath = mProjectPath.lexically_normal();
            }
        }
    }
}
