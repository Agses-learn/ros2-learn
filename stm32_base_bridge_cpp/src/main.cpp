#include "bridge_node.hpp"

#include <rclcpp/rclcpp.hpp>

#include <memory>
#include <exception>

int main(int argc, char** argv)
{
    // 1. 初始化 ROS 2
    rclcpp::init(argc, argv);

    int exit_code = 0;

    try
    {
        // 2. 创建 BridgeNode 对象
        auto node = std::make_shared<BridgeNode>();

        // 3. 执行节点回调
        rclcpp::spin(node);
    }
    catch (const std::exception& e)
    {
        RCLCPP_FATAL(
            rclcpp::get_logger("stm32_base_bridge"),
            "BridgeNode failed: %s",
            e.what()
        );

        exit_code = 1;
    }

    // 4. 关闭 ROS 2
    if (rclcpp::ok())
    {
        rclcpp::shutdown();
    }

    return exit_code;
}