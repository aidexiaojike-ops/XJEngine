#ifndef XJ_APPLICATION_H
#define XJ_APPLICATION_H

#include "Edit/SpdlogDebug.h"
#include "Edit/XJGlfwWindow.h"
#include "Input/XJInput.h"
#include "Diagnostics/XJPerformanceData.h"
#include "Render/XJRenderContext.h"

#include <chrono>
#include <filesystem>
#include <memory>

namespace XJ
{
 
    struct AppSettings
    {
        // 可以在这里添加应用程序的配置选项，例如窗口标题、初始窗口大小等
        int windowWidth = 1600;
        int windowHeight = 1200;
        const char *title = "XJEngine Application";
    };

    class XJApplication
    {
        public:
            XJApplication();
            virtual ~XJApplication();

            std::chrono::steady_clock::time_point XJGetStartTimePoint() const { return mStartTimePoint; }

            void Start(int argc, char* argv[]);
            void Stop();
            void MainLoop();

            void Pause() { bPaused = true; }
            void Resume() {if(bPaused) bPaused = false; }
            bool XJGetPaused() const { return bPaused; }

            float XJGetStartTimeSecond() const { return std::chrono::duration<float>(std::chrono::steady_clock::now() - mStartTimePoint).count(); }
            uint64_t XJGetFrameIndex() const {return mFrameIndex;}//帧的Index

            XJGlfwWindow* XJGetWindow() const { return mWindow.get(); }

            const XJInputState& XJGetInputState() const { return mInput.GetInputState(); }

            // 命令行 --project <path> 指定的项目根目录；为空表示未指定。
            std::filesystem::path XJGetProjectPath() const { return mProjectPath; }
            const std::filesystem::path& XJGetLaunchWorkingDirectory() const { return mLaunchWorkingDirectory; }

            XJCompletedFrameStatistics GetCompletedFrameStatistics() const { return mCompletedFrameStatistics; }
        protected:
            virtual void OnConfiguration(AppSettings *appSettings){}
            virtual void OnInit(){}
            virtual void OnBeginFrame() {}
            virtual void OnUpdate(float deltaTime) {}
            virtual void OnEndFrame() {}
            virtual void OnRender() {}
            virtual void OnDestroy() {}

            std::chrono::steady_clock::time_point mStartTimePoint;//程序开始时间点
            std::chrono::steady_clock::time_point mLastTimePoint;//上次更新时间点
            std::unique_ptr<XJGlfwWindow> mWindow;
            std::unique_ptr<XJRenderContext> mRenderContext;
        private:
            void ConfigureWorkingDirectory();
            void ParseArgs(int argc, char* argv[]);//解析命令行参数

            std::unique_ptr<SpdlogDebug>       mSpdlogDebug;//日志对象
            XJInput mInput;
            AppSettings mAppSettings;//应用程序设置

          
            uint64_t mFrameIndex = 0;//帧索引
            bool bPaused = false;//是否暂停
            bool mStopped = true;//Stop 幂等，并支持 Start 部分失败后的回滚

            std::filesystem::path mProjectPath;// --project 指定的项目根目录
            std::filesystem::path mLaunchWorkingDirectory;//解析相对 --project 时使用的原始启动目录

            XJCompletedFrameStatistics mCompletedFrameStatistics;//已完成帧统计数据


    };
}

#endif
