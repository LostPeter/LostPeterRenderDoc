/******************************************************************************
 * The MIT License (MIT)
 *
 * Copyright (c) 2022-2026 Baldur Karlsson
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 ******************************************************************************/

#pragma once
#include <QFrame>
#include "Code/Interface/QRDInterface.h"

class PipelineStateViewer;
class PipelineFlowChart;
class QSpinBox;
class QComboBox;
class QStackedWidget;
class QLabel;
class QCheckBox;
class QPushButton;
class QVBoxLayout;
class RDTreeWidget;
class RDTreeWidgetItem;

class MetalPipelineStateViewer : public QFrame, public ICaptureViewer
{
  Q_OBJECT
public:
  MetalPipelineStateViewer(ICaptureContext &ctx, PipelineStateViewer &common, QWidget *parent);
  void OnCaptureLoaded() override;
  void OnCaptureClosed() override;
  void OnSelectedEventChanged(uint32_t eventId) override {}
  void OnEventChanged(uint32_t eventId) override;
  void SelectPipelineStage(PipelineStage stage);
  ResourceId GetResource(RDTreeWidgetItem *item);

private:
  ICaptureContext &m_Ctx;
  PipelineStateViewer &m_Common;
  MetalPipe::State m_State;
  uint64_t m_Request = 0;
  PipelineFlowChart *m_Flow;
  QComboBox *m_Stage;
  QStackedWidget *m_Pages;
  QLabel *m_Summary;
  QCheckBox *m_ShowEmpty;
  QPushButton *m_Export;
  QPushButton *m_DebugThread;
  QSpinBox *m_Group[3], *m_Thread[3];
  QLabel *m_DebugStatus;
  bool m_CanDebug = false;
  QString m_DebugReason;
  void debugThread();
  void viewShader(int stage);
  void debugGraphics(int stage);
  void shaderControls(QVBoxLayout *layout,int stage);
  QPushButton *m_ViewShader[3], *m_DebugGraphics[2];
  QSpinBox *m_Invocation[2][2];
  QLabel *m_ShaderStatus[2];
  QVector<RDTreeWidget *> m_Trees;
  RDTreeWidget *m_Draw, *m_Attributes, *m_Layouts, *m_Index;
  RDTreeWidget *m_Functions[3], *m_Buffers[3], *m_Textures[3], *m_Samplers[3];
  RDTreeWidget *m_Dispatch, *m_ThreadMemory;
  RDTreeWidget *m_Raster, *m_Viewports, *m_Scissors, *m_Depth, *m_Stencil;
  RDTreeWidget *m_Attachments, *m_Clear, *m_Blends, *m_Pass;
  QVBoxLayout *page(const QString &name);
  RDTreeWidget *table(QVBoxLayout *layout, const QString &name, const QStringList &columns);
  void addRow(RDTreeWidget *tree, const QVariantList &values, ResourceId id = ResourceId(),
              uint64_t offset = 0, uint64_t size = UINT64_MAX, const bytebuf &bytes = bytebuf());
  void refresh();
  void fillShader(int stage, const MetalPipe::Shader &shader);
  void activate(RDTreeWidgetItem *item, int column);
  void exportHTML();
};
