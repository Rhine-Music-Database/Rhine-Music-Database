#pragma once

// 按实际抽取进度隐藏架体，窗口放宽时等待镜头适配，避免过渡中重新遮住唱片。
bool songPageRackHidden(bool portrait, bool viewer, double aspect, double detail, bool cameraSettled,
                        bool previouslyHidden);
