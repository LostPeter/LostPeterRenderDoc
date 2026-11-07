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

#include "MetalPipelineStateViewer.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFile>
#include <QGroupBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QSpinBox>
#include <QHBoxLayout>
#include <atomic>
#include <QVBoxLayout>
#include <QXmlStreamWriter>
#include "Code/QRDUtils.h"
#include "Code/Resources.h"
#include "Widgets/PipelineFlowChart.h"
#include "Widgets/Extended/RDHeaderView.h"
#include "Widgets/Extended/RDTreeWidget.h"
#include "PipelineStateViewer.h"

struct MetalResourceTag
{
  ResourceId id;
  uint64_t offset = 0, size = UINT64_MAX;
  bytebuf inlineData;
};
Q_DECLARE_METATYPE(MetalResourceTag);

static QString nativeName(const rdcstr &value)
{
  QString text = value;
  return text.startsWith(lit("MTL")) ? text.mid(3) : text;
}
static QString number(double value) { return QString::number(value, 'g', 8); }
static QString yesNo(bool value) { return value ? lit("Yes") : lit("No"); }
static QString vectorText(const FloatVector &v)
{ return QFormatStr("%1, %2, %3, %4").arg(number(v.x)).arg(number(v.y)).arg(number(v.z)).arg(number(v.w)); }
static QString hexMask(uint32_t value) { return lit("0x") + QString::number(value, 16); }

static void finishTable(RDTreeWidget *tree)
{
  tree->endUpdate();
  // Compact small binding tables, but keep large slot ranges scrollable.
  const int rowHeight = qMax(tree->fontMetrics().height() + 8, tree->sizeHintForRow(0));
  const int rows = qBound(1, tree->topLevelItemCount(), 8);
  // Reserve scrollbar space even on hidden stages, whose column layout is deferred.
  tree->setFixedHeight(tree->header()->sizeHint().height() + rows * rowHeight +
                       tree->horizontalScrollBar()->sizeHint().height() +
                       2 * tree->frameWidth() + 4);
}

MetalPipelineStateViewer::MetalPipelineStateViewer(ICaptureContext &ctx, PipelineStateViewer &common,
                                                   QWidget *parent)
    : QFrame(parent), m_Ctx(ctx), m_Common(common)
{
  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->setContentsMargins(4, 4, 4, 4);
  QHBoxLayout *controls = new QHBoxLayout;
  controls->addWidget(new QLabel(tr("Stage"), this));
  m_Stage = new QComboBox(this);
  m_Stage->setAccessibleName(tr("Metal pipeline stage"));
  m_Stage->addItems({tr("Vertex Input"), tr("Vertex Function"), tr("Rasterizer"),
                     tr("Fragment Function"), tr("Depth / Stencil"), tr("Render Attachments"),
                     tr("Compute")});
  controls->addWidget(m_Stage);
  m_ShowEmpty = new QCheckBox(tr("Show Empty Slots"), this);
  m_ShowEmpty->setToolTip(tr("Include empty slots in captured Metal descriptors and binding ranges."));
  controls->addWidget(m_ShowEmpty);
  controls->addStretch();
  m_Export = new QPushButton(tr("Export HTML"), this); controls->addWidget(m_Export);
  layout->addLayout(controls);
  m_Flow = new PipelineFlowChart(this);
  m_Flow->setStages({lit("VTX"),lit("VS"),lit("RS"),lit("FS"),lit("DS"),lit("FB"),lit("CS")},
                   {tr("Vertex Input"),tr("Vertex Function"),tr("Rasterizer"),tr("Fragment Function"),
                    tr("Depth / Stencil"),tr("Render Attachments"),tr("Compute")});
  m_Flow->setIsolatedStage(6);
  m_Flow->setMinimumHeight(72);
  layout->addWidget(m_Flow);
  m_Summary = new QLabel(this); m_Summary->setWordWrap(true); layout->addWidget(m_Summary);
  m_Pages = new QStackedWidget(this); layout->addWidget(m_Pages, 1);

  auto input = page(tr("Vertex Input"));
  m_Draw = table(input, tr("Draw"), {tr("Parameter"), tr("Value")});
  m_Attributes = table(input, tr("Vertex Attributes — MTLVertexDescriptor"),
                       {tr("Attribute"), tr("Format"), tr("Buffer Slot"), tr("Relative Offset")});
  m_Layouts = table(input, tr("Vertex Buffer Layouts"),
                    {tr("Slot"), tr("Buffer"), tr("Stride"), tr("Offset"), tr("Step Function"), tr("Step Rate"), tr("Bytes Available"),tr("Go")});
  m_Index = table(input, tr("Index Buffer — Draw Argument"),
                  {tr("Buffer"),tr("Index Type"),tr("Byte Offset"),tr("Bytes Available"),tr("Go")});
  input->addStretch();
  for(int stage = 0; stage < 2; stage++)
  {
    // Rasterizer occupies the third flow stage, between vertex and fragment functions.
    if(stage == 1)
    {
      auto raster = page(tr("Rasterizer"));
      m_Raster = table(raster,tr("Rasterization"),{tr("Parameter"),tr("Value")});
      m_Viewports = table(raster,tr("Viewport"),{tr("X"),tr("Y"),tr("Width"),tr("Height"),tr("Min Depth"),tr("Max Depth")});
      m_Scissors = table(raster,tr("Scissor"),{tr("X"),tr("Y"),tr("Width"),tr("Height")}); raster->addStretch();
    }
    auto shader = page(stage == 0 ? tr("Vertex Function") : tr("Fragment Function"));
    m_Functions[stage] = table(shader,tr("Function"),{tr("Entry Point"),tr("Function Resource"),tr("Go")});
    shaderControls(shader,stage);
    m_Buffers[stage] = table(shader,tr("Buffers / Inline Bytes"),{tr("Slot"),tr("Resource / Inline Data"),tr("Offset"),tr("Bytes Available"),tr("Go")});
    m_Textures[stage] = table(shader,tr("Textures"),{tr("Slot"),tr("Resource"),tr("Type"),tr("Dimensions"),tr("Format"),tr("Mips"),tr("Layers"),tr("Go")});
    m_Samplers[stage] = table(shader,tr("Samplers — Independent Metal Bindings"),{tr("Slot"),tr("Sampler"),tr("Min / Mag / Mip"),tr("Address U / V / W"),tr("LOD Min / Max / Bias"),tr("Anisotropy"),tr("Compare"),tr("Coordinates"),tr("Go")});
    shader->addStretch();
  }
  auto depth = page(tr("Depth / Stencil"));
  m_Depth = table(depth,tr("Depth State — MTLDepthStencilState"),{tr("Parameter"),tr("Value")});
  m_Stencil = table(depth,tr("Stencil Faces"),{tr("Face"),tr("Compare"),tr("Fail"),tr("Depth Fail"),tr("Pass"),tr("Read Mask"),tr("Write Mask"),tr("Reference")}); depth->addStretch();
  auto attachments = page(tr("Render Attachments"));
  m_Pass = table(attachments,tr("Render Pipeline / Pass"),{tr("Parameter"),tr("Value")});
  m_Attachments = table(attachments,tr("Attachments — MTLRenderPassDescriptor"),{tr("Slot"),tr("Texture"),tr("Format"),tr("Mip / Slice / Plane"),tr("Load"),tr("Store"),tr("Resolve Texture"),tr("Resolve Mip / Slice / Plane"),tr("Go")});
  m_Clear = table(attachments,tr("Load / Store Details"),{tr("Attachment"),tr("Clear Value"),tr("Store Options")});
  m_Blends = table(attachments,tr("Color Blending"),{tr("Slot"),tr("Enabled"),tr("RGB Source"),tr("RGB Dest"),tr("RGB Op"),tr("Alpha Source"),tr("Alpha Dest"),tr("Alpha Op"),tr("Write Mask")}); attachments->addStretch();
  auto compute = page(tr("Compute"));
  shaderControls(compute,2);
  auto debugRow = new QHBoxLayout;
  debugRow->addWidget(new QLabel(tr("Group"),this));
  for(int i=0;i<3;i++) { m_Group[i]=new QSpinBox(this); m_Group[i]->setPrefix(QString(QChar('X'+i))+lit(": ")); debugRow->addWidget(m_Group[i]); }
  debugRow->addWidget(new QLabel(tr("Thread"),this));
  for(int i=0;i<3;i++) { m_Thread[i]=new QSpinBox(this); m_Thread[i]->setPrefix(QString(QChar('X'+i))+lit(": ")); debugRow->addWidget(m_Thread[i]); }
  m_DebugThread=new QPushButton(tr("Debug Thread"),this);debugRow->addWidget(m_DebugThread);
  connect(m_DebugThread,&QPushButton::clicked,this,&MetalPipelineStateViewer::debugThread);
  compute->addLayout(debugRow);
  m_DebugStatus=new QLabel(tr("Select a compute dispatch for AIR instruction debugging."),this);m_DebugStatus->setWordWrap(true);compute->addWidget(m_DebugStatus);
  m_Dispatch = table(compute,tr("Dispatch / MTLComputePipelineState"),{tr("Parameter"),tr("Value")});
  m_Functions[2] = table(compute,tr("Compute Function"),{tr("Entry Point"),tr("Function Resource"),tr("Go")});
  m_Buffers[2] = table(compute,tr("Compute Buffers / Inline Bytes"),{tr("Slot"),tr("Resource / Inline Data"),tr("Offset"),tr("Bytes Available"),tr("Go")});
  m_Textures[2] = table(compute,tr("Compute Textures"),{tr("Slot"),tr("Resource"),tr("Type"),tr("Dimensions"),tr("Format"),tr("Mips"),tr("Layers"),tr("Go")});
  m_Samplers[2] = table(compute,tr("Compute Samplers"),{tr("Slot"),tr("Sampler"),tr("Min / Mag / Mip"),tr("Address U / V / W"),tr("LOD Min / Max / Bias"),tr("Anisotropy"),tr("Compare"),tr("Coordinates"),tr("Go")});
  m_ThreadMemory = table(compute,tr("Dynamic Threadgroup Memory"),{tr("Slot"),tr("Bytes")});
  compute->addStretch();
  connect(m_Flow,&PipelineFlowChart::stageSelected,m_Stage,&QComboBox::setCurrentIndex);
  connect(m_Stage,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int index) {
    m_Pages->setCurrentIndex(index); m_Flow->setSelectedStage(index);
  });
  connect(m_ShowEmpty,&QCheckBox::toggled,this,[this]() { refresh(); });
  connect(m_Export,&QPushButton::clicked,this,&MetalPipelineStateViewer::exportHTML);
  refresh();
}

QVBoxLayout *MetalPipelineStateViewer::page(const QString &name)
{
  QScrollArea *scroll = new QScrollArea(this); scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame); scroll->setAccessibleName(name);
  QWidget *content = new QWidget(scroll); QVBoxLayout *layout = new QVBoxLayout(content);
  scroll->setWidget(content); m_Pages->addWidget(scroll); return layout;
}
RDTreeWidget *MetalPipelineStateViewer::table(QVBoxLayout *layout, const QString &name,
                                              const QStringList &columns)
{
  QGroupBox *box = new QGroupBox(name,this); QVBoxLayout *group = new QVBoxLayout(box);
  RDTreeWidget *tree = new RDTreeWidget(box); tree->setAccessibleName(name);
  tree->setColumns(columns); tree->setRootIsDecorated(false); tree->setAlternatingRowColors(true);
  auto header = new RDHeaderView(Qt::Horizontal,tree); tree->setHeader(header);
  QList<int> stretch;
  for(int column=0;column<columns.size();column++) stretch.push_back(columns[column]==tr("Go") ? -1 : 2);
  if(columns.size()==2) { stretch[0]=2; stretch[1]=5; }
  else if(columns.size()>2) stretch[1]=4;
  header->setColumnStretchHints(stretch);
  tree->setInstantTooltips(true); tree->setClearSelectionOnFocusLoss(true);
  if(columns.last() == tr("Go")) tree->setHoverIconColumn(columns.size()-1,Icons::action(),Icons::action_hover());
  connect(tree,&RDTreeWidget::itemActivated,this,[this](RDTreeWidgetItem *item,int column) { activate(item,column); });
  m_Common.SetupResourceView(tree); m_Trees.push_back(tree);
  group->addWidget(tree); layout->addWidget(box); return tree;
}
void MetalPipelineStateViewer::addRow(RDTreeWidget *tree, const QVariantList &values, ResourceId id,
                                     uint64_t offset, uint64_t size, const bytebuf &bytes)
{
  auto item = new RDTreeWidgetItem(values);
  MetalResourceTag tag; tag.id=id; tag.offset=offset; tag.size=size; tag.inlineData=bytes;
  item->setTag(QVariant::fromValue(tag)); tree->addTopLevelItem(item);
}
ResourceId MetalPipelineStateViewer::GetResource(RDTreeWidgetItem *item)
{ return item ? item->tag().value<MetalResourceTag>().id : ResourceId(); }
void MetalPipelineStateViewer::OnCaptureLoaded() { OnEventChanged(m_Ctx.CurEvent()); }
void MetalPipelineStateViewer::OnCaptureClosed()
{ ++m_Request; m_CanDebug=false; m_State=MetalPipe::State(); refresh(); }
void MetalPipelineStateViewer::OnEventChanged(uint32_t eventId)
{
  uint64_t request=++m_Request; QPointer<MetalPipelineStateViewer> self(this);
  m_Ctx.Replay().AsyncInvoke([self,eventId,request](IReplayController *controller) {
    MetalPipe::State state=controller->GetMetalPipelineState();
    auto reflection=controller->GetPipelineState().GetShaderReflection(ShaderStage::Compute);
    bool debuggable=reflection && reflection->debugInfo.debuggable;
    QString reason=reflection ? QString(reflection->debugInfo.debugStatus) : QString();
    GUIInvoke::call(qApp,[self,eventId,request,state,debuggable,reason]() {
      if(!self || self->m_Request!=request || !self->m_Ctx.IsCaptureLoaded() || self->m_Ctx.CurEvent()!=eventId) return;
      self->m_State=state; self->m_CanDebug=debuggable; self->m_DebugReason=reason; self->refresh();
    });
  });
}
void MetalPipelineStateViewer::SelectPipelineStage(PipelineStage stage)
{
  int index=0;
  if(stage==PipelineStage::VertexShader) index=1;
  else if(stage==PipelineStage::Rasterizer) index=2;
  else if(stage==PipelineStage::PixelShader) index=3;
  else if(stage==PipelineStage::ColorDepthOutput) index=5;
  else if(stage==PipelineStage::ComputeShader) index=6;
  m_Stage->setCurrentIndex(index);
}

void MetalPipelineStateViewer::fillShader(int stage,const MetalPipe::Shader &shader)
{
  addRow(m_Functions[stage],{shader.entryPoint.empty() ? tr("Not bound") : QString(shader.entryPoint),
                            QVariant::fromValue(shader.function),QString()},shader.function);
  const ShaderStage kind=stage==0 ? ShaderStage::Vertex : stage==1 ? ShaderStage::Pixel : ShaderStage::Compute;
  const auto *reflection=m_Ctx.CurPipelineState().GetShaderReflection(kind);
  m_ViewShader[stage]->setEnabled(shader.function!=ResourceId() && reflection);
  if(stage<2)
  {
    m_DebugGraphics[stage]->setEnabled(reflection && reflection->debugInfo.debuggable && m_Ctx.CurAction() && bool(m_Ctx.CurAction()->flags&ActionFlags::Drawcall));
    m_ShaderStatus[stage]->setText(!reflection ? tr("Shader is unavailable.") : !reflection->debugInfo.debuggable ? QString(reflection->debugInfo.debugStatus) : tr("GPU AIR instruction trace: step, step back, registers and breakpoints. Select a vertex/instance or pixel in native Metal coordinates. MSL appears when captured source is available."));
  }
  uint32_t maxSlot=0;
  for(const auto &binding:shader.buffers) maxSlot=qMax(maxSlot,binding.slot);
  for(uint32_t slot=0;slot<=maxSlot;slot++)
  {
    const MetalPipe::BufferBinding *binding=NULL;
    for(const auto &candidate:shader.buffers) if(candidate.slot==slot) { binding=&candidate; break; }
    if(!binding || (binding->buffer.resourceId==ResourceId() && binding->inlineData.empty()))
    { if(m_ShowEmpty->isChecked()) addRow(m_Buffers[stage],{slot,tr("Empty"),lit("—"),lit("—"),QString()}); continue; }
    bool inlineBytes=!binding->inlineData.empty();
    QVariant resource=inlineBytes ? QVariant(tr("Inline bytes (%1)").arg(binding->inlineData.size())) : QVariant::fromValue(binding->buffer.resourceId);
    addRow(m_Buffers[stage],{slot,resource,inlineBytes ? 0 : qulonglong(binding->buffer.byteOffset),
                            qulonglong(inlineBytes ? binding->inlineData.size() : binding->buffer.byteSize),QString()},
           binding->buffer.resourceId,binding->buffer.byteOffset,binding->buffer.byteSize,binding->inlineData);
  }
  maxSlot=0; for(const auto &binding:shader.textures) maxSlot=qMax(maxSlot,binding.slot);
  for(uint32_t slot=0;slot<=maxSlot;slot++)
  {
    const MetalPipe::TextureBinding *binding=NULL;
    for(const auto &candidate:shader.textures) if(candidate.slot==slot) { binding=&candidate; break; }
    if(!binding || binding->resource==ResourceId())
    { if(m_ShowEmpty->isChecked()) addRow(m_Textures[stage],{slot,tr("Empty"),QString(),QString(),QString(),QString(),QString(),QString()}); continue; }
    const TextureDescription *texture=m_Ctx.GetTexture(binding->resource);
    QString dimensions=texture ? QFormatStr("%1 × %2 × %3").arg(texture->width).arg(texture->height).arg(texture->depth) : tr("Unknown");
    addRow(m_Textures[stage],{slot,QVariant::fromValue(binding->resource),texture ? ToQStr(texture->type) : tr("Unknown"),dimensions,
                             texture ? QString(texture->format.Name()) : QString(),texture ? texture->mips : 0,
                             texture ? texture->arraysize : 0,QString()},binding->resource);
  }
  maxSlot=0; for(const auto &binding:shader.samplers) maxSlot=qMax(maxSlot,binding.slot);
  for(uint32_t slot=0;slot<=maxSlot;slot++)
  {
    const MetalPipe::SamplerBinding *binding=NULL;
    for(const auto &candidate:shader.samplers) if(candidate.slot==slot) { binding=&candidate; break; }
    if(!binding || binding->descriptor.object==ResourceId())
    { if(m_ShowEmpty->isChecked()) addRow(m_Samplers[stage],{slot,tr("Empty"),QString(),QString(),QString(),QString(),QString(),QString(),QString()}); continue; }
    const auto &sampler=binding->descriptor;
    QString filter=QString(ToQStr(sampler.filter.minify))+lit(" / ")+ToQStr(sampler.filter.magnify)+lit(" / ")+ToQStr(sampler.filter.mip);
    QString address=ToQStr(sampler.addressU)+lit(" / ")+ToQStr(sampler.addressV)+lit(" / ")+ToQStr(sampler.addressW);
    QString lod=number(sampler.minLOD)+lit(" / ")+(sampler.maxLOD>1e30f ? tr("No clamp") : number(sampler.maxLOD))+lit(" / ")+number(sampler.mipBias);
    QString comparison=sampler.filter.filter==FilterFunction::Comparison ? ToQStr(sampler.compareFunction) : tr("Disabled");
    addRow(m_Samplers[stage],{slot,QVariant::fromValue(sampler.object),filter,address,lod,number(sampler.maxAnisotropy),comparison,
                             sampler.unnormalized ? tr("Pixel") : tr("Normalized"),QString()},sampler.object);
  }
}
void MetalPipelineStateViewer::refresh()
{
  for(auto tree:m_Trees) { tree->beginUpdate(); tree->clear(); }
  for(auto button:m_ViewShader) button->setEnabled(false);
  for(auto button:m_DebugGraphics) button->setEnabled(false);
  const auto &state=m_State;
  m_Export->setEnabled(state.valid);
  const auto *action=m_Ctx.CurAction();
  m_DebugThread->setEnabled(state.valid && state.computeActive && m_CanDebug && action && bool(action->flags & ActionFlags::Dispatch));
  m_DebugStatus->setText(m_CanDebug ? tr("AIR instruction debugging: GPU register values, step forward/backward and breakpoints. Optimised AIR may differ from source statements.") : m_DebugReason.isEmpty() ? tr("Select a compute dispatch for AIR instruction debugging.") : m_DebugReason);
  if(state.computeActive) for(int i=0;i<3;i++)
  {
    uint32_t threads=state.threadsPerThreadgroup[i],groups=state.dispatchSize[i];
    if(state.dispatchUsesThreads && threads)groups=(groups+threads-1)/threads;
    m_Group[i]->setMaximum(int(qMin(groups ? groups-1 : 0, uint32_t(INT_MAX))));
    m_Thread[i]->setMaximum(int(qMin(threads ? threads-1 : 0, uint32_t(INT_MAX))));
  }
  m_Flow->setStagesEnabled({state.valid && !state.computeActive,
                            state.valid && !state.computeActive && state.vertex.function!=ResourceId(),
                            state.valid && !state.computeActive,
                            state.valid && !state.computeActive && state.fragment.function!=ResourceId(),
                            state.valid && !state.computeActive,state.valid && !state.computeActive,
                            state.valid && state.computeActive});
  if(!state.valid)
  {
    m_Summary->setText(m_Ctx.IsCaptureLoaded() ? tr("No Metal render pipeline is bound at this event. Select a captured draw.") : tr("Load a Metal capture to inspect its render pipeline."));
    for(auto tree:m_Trees) finishTable(tree);
    return;
  }
  m_Summary->setText(tr("EID %1  •  %2  •  %3").arg(state.eventId).arg(m_Ctx.GetResourceName(state.pipeline))
                      .arg(state.label.empty() ? (state.computeActive ? tr("MTLComputePipelineState") : tr("MTLRenderPipelineState")) : QString(state.label)));
  if(state.computeActive)
  {
    if(m_Stage->currentIndex() != 6) m_Stage->setCurrentIndex(6);
    auto dimensions = [](const rdcarray<uint32_t> &v) {
      return v.size() == 3 ? QFormatStr("%1 × %2 × %3").arg(v[0]).arg(v[1]).arg(v[2]) : QString();
    };
    addRow(m_Dispatch,{tr("Dispatch method"),state.indirectBuffer!=ResourceId() ? tr("dispatchThreadgroups (indirect)") : state.dispatchUsesThreads ? tr("dispatchThreads") : tr("dispatchThreadgroups")});
    addRow(m_Dispatch,{state.dispatchUsesThreads ? tr("Grid threads") : tr("Threadgroups per grid"),dimensions(state.dispatchSize)});
    addRow(m_Dispatch,{tr("Threads per threadgroup"),dimensions(state.threadsPerThreadgroup)});
    addRow(m_Dispatch,{tr("Dispatch type"),QString(state.dispatchType)});
    addRow(m_Dispatch,{tr("Thread execution width"),qulonglong(state.threadExecutionWidth)});
    addRow(m_Dispatch,{tr("Maximum threads per threadgroup"),qulonglong(state.maxTotalThreadsPerThreadgroup)});
    addRow(m_Dispatch,{tr("Static threadgroup memory bytes"),qulonglong(state.staticThreadgroupMemoryLength)});
    if(state.indirectBuffer!=ResourceId())
    { addRow(m_Dispatch,{tr("Indirect argument buffer"),QVariant::fromValue(state.indirectBuffer)},state.indirectBuffer,state.indirectOffset,12);
      addRow(m_Dispatch,{tr("Indirect argument offset"),qulonglong(state.indirectOffset)}); }
    fillShader(2,state.compute);
    for(uint32_t slot=0;slot<state.threadgroupMemory.size();slot++)
      if(state.threadgroupMemory[slot] || m_ShowEmpty->isChecked()) addRow(m_ThreadMemory,{slot,qulonglong(state.threadgroupMemory[slot])});
    for(auto tree:m_Trees) finishTable(tree);
    return;
  }
  if(m_Stage->currentIndex() == 6) m_Stage->setCurrentIndex(0);
  addRow(m_Draw,{tr("Primitive topology"),ToQStr(state.topology)});
  addRow(m_Draw,{tr("Draw type"),state.indexed ? tr("Indexed") : tr("Non-indexed")});
  addRow(m_Draw,{tr("Vertex / index count"),qulonglong(state.count)});
  addRow(m_Draw,{tr("Instances"),qulonglong(state.instances)});
  addRow(m_Draw,{state.indexed ? tr("First index") : tr("First vertex"),qulonglong(state.first)});
  addRow(m_Draw,{tr("Base vertex / base instance"),QFormatStr("%1 / %2").arg(qlonglong(state.baseVertex)).arg(qulonglong(state.baseInstance))});
  for(const auto &attribute:state.attributes)
    addRow(m_Attributes,{attribute.index,nativeName(attribute.format),attribute.bufferSlot,qulonglong(attribute.byteOffset)});
  if(state.attributes.empty()) addRow(m_Attributes,{tr("No fixed attributes"),tr("Function may use vertex_id or buffer pulling"),QString(),QString()});
  for(const auto &layout:state.layouts)
  {
    const MetalPipe::BufferBinding *binding=NULL;
    for(const auto &candidate:state.vertex.buffers) if(candidate.slot==layout.slot) { binding=&candidate; break; }
    ResourceId id=binding ? binding->buffer.resourceId : ResourceId();
    addRow(m_Layouts,{layout.slot,QVariant::fromValue(id),qulonglong(layout.stride),qulonglong(binding ? binding->buffer.byteOffset : 0),
                      nativeName(layout.stepFunction),qulonglong(layout.stepRate),qulonglong(binding ? binding->buffer.byteSize : 0),QString()},
           id,binding ? binding->buffer.byteOffset : 0,binding ? binding->buffer.byteSize : 0);
  }
  const auto &index=state.indexBuffer;
  if(state.indexed) addRow(m_Index,{QVariant::fromValue(index.resourceId),index.byteStride==2 ? lit("UInt16") : lit("UInt32"),
                                    qulonglong(index.byteOffset),qulonglong(index.byteSize>index.byteOffset ? index.byteSize-index.byteOffset : 0),QString()},
                           index.resourceId,index.byteOffset,index.byteSize>index.byteOffset ? index.byteSize-index.byteOffset : 0);
  else addRow(m_Index,{tr("Not used by this draw"),QString(),QString(),QString(),QString()});
  fillShader(0,state.vertex); fillShader(1,state.fragment);
  const auto &raster=state.rasterizer;
  addRow(m_Raster,{tr("Cull mode"),nativeName(raster.cullMode)});
  addRow(m_Raster,{tr("Front-facing winding"),nativeName(raster.winding)});
  addRow(m_Raster,{tr("Triangle fill mode"),nativeName(raster.fillMode)});
  addRow(m_Raster,{tr("Depth clip mode"),nativeName(raster.depthClipMode)});
  addRow(m_Raster,{tr("Depth bias / slope scale / clamp"),number(raster.depthBias)+lit(" / ")+number(raster.slopeScale)+lit(" / ")+number(raster.depthBiasClamp)});
  addRow(m_Raster,{tr("Rasterization enabled"),yesNo(state.rasterizationEnabled)});
  const auto &viewport=raster.viewport;
  addRow(m_Viewports,{number(viewport.x),number(viewport.y),number(viewport.width),number(viewport.height),number(viewport.minDepth),number(viewport.maxDepth)});
  const auto &scissor=raster.scissor;
  addRow(m_Scissors,{scissor.x,scissor.y,scissor.width,scissor.height});
  const auto &depth=state.depthStencil;
  addRow(m_Depth,{tr("State object"),depth.state==ResourceId() ? QVariant(tr("None — Metal defaults")) : QVariant::fromValue(depth.state)},depth.state);
  addRow(m_Depth,{tr("Depth comparison"),ToQStr(depth.depthCompare)});
  addRow(m_Depth,{tr("Depth write"),yesNo(depth.depthWrite)});
  for(int face=0;face<2;face++)
  {
    const auto &stencil=face==0 ? depth.front : depth.back;
    addRow(m_Stencil,{face==0 ? tr("Front") : tr("Back"),ToQStr(stencil.compare),nativeName(stencil.failOperation),
                      nativeName(stencil.depthFailOperation),nativeName(stencil.passOperation),hexMask(stencil.readMask),hexMask(stencil.writeMask),hexMask(stencil.reference)});
  }
  addRow(m_Pass,{tr("Render pipeline"),QVariant::fromValue(state.pipeline)},state.pipeline);
  addRow(m_Pass,{tr("Raster sample count"),state.sampleCount});
  addRow(m_Pass,{tr("Render target array length"),state.renderTargetArrayLength});
  addRow(m_Pass,{tr("Alpha to coverage"),yesNo(state.alphaToCoverage)});
  addRow(m_Pass,{tr("Alpha to one"),yesNo(state.alphaToOne)});
  addRow(m_Pass,{tr("Blend constant (RGBA)"),vectorText(state.blendColor)});
  for(const auto &attachment:state.attachments)
  {
    if(attachment.resource==ResourceId() && !m_ShowEmpty->isChecked()) continue;
    const auto *texture=m_Ctx.GetTexture(attachment.resource);
    addRow(m_Attachments,{QString(attachment.name),QVariant::fromValue(attachment.resource),texture ? QString(texture->format.Name()) : tr("Unbound"),
                          QFormatStr("%1 / %2 / %3").arg(attachment.mip).arg(attachment.slice).arg(attachment.depthPlane),
                          nativeName(attachment.loadAction),nativeName(attachment.storeAction),QVariant::fromValue(attachment.resolveResource),
                          QFormatStr("%1 / %2 / %3").arg(attachment.resolveMip).arg(attachment.resolveSlice).arg(attachment.resolveDepthPlane),QString()},
           attachment.resource);
    QString clear=attachment.name=="Depth" ? number(attachment.clearDepth) :
                  (attachment.name=="Stencil" ? hexMask(attachment.clearStencil) : vectorText(attachment.clearColor));
    if(attachment.loadAction!="MTLLoadActionClear") clear=tr("Not used (%1)").arg(nativeName(attachment.loadAction));
    addRow(m_Clear,{QString(attachment.name),clear,nativeName(attachment.storeOptions)});
  }
  for(const auto &blend:state.blends)
  {
    QString writes;
    // MTLColorWriteMask uses R=8, G=4, B=2, A=1.
    const char *channels="RGBA";
    for(int channel=0;channel<4;channel++) if(blend.writeMask & (8U>>channel)) writes+=QLatin1Char(channels[channel]);
    addRow(m_Blends,{blend.slot,yesNo(blend.enabled),nativeName(blend.sourceRGB),nativeName(blend.destinationRGB),nativeName(blend.operationRGB),
                     nativeName(blend.sourceAlpha),nativeName(blend.destinationAlpha),nativeName(blend.operationAlpha),writes.isEmpty() ? tr("None") : writes});
  }
  for(auto tree:m_Trees) finishTable(tree);
}
void MetalPipelineStateViewer::activate(RDTreeWidgetItem *item, int column)
{
  if(!item) return;
  for(int stage=0;stage<3;stage++) if(item->treeWidget()==m_Functions[stage]) {viewShader(stage);return;}
  auto tag=item->tag().value<MetalResourceTag>();
  QVariant cell=item->data(column,Qt::DisplayRole);
  if(cell.canConvert<ResourceId>() && cell.value<ResourceId>()!=ResourceId()) tag.id=cell.value<ResourceId>();
  if(!tag.inlineData.empty())
  {
    auto dialog=new QDialog(this); dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Metal Inline Bytes")); dialog->resize(680,380);
    auto layout=new QVBoxLayout(dialog); auto text=new QPlainTextEdit(dialog); text->setReadOnly(true);
    QString bytes;
    for(size_t offset=0;offset<tag.inlineData.size();offset+=16)
    {
      bytes+=QString::number(qulonglong(offset),16).rightJustified(4,QLatin1Char('0'))+lit(":  ");
      for(size_t i=offset;i<qMin(offset+16,tag.inlineData.size());i++) bytes+=QString::number(tag.inlineData[i],16).rightJustified(2,QLatin1Char('0'))+lit(" ");
      bytes+=QLatin1Char('\n');
    }
    text->setPlainText(bytes); layout->addWidget(text); dialog->show(); return;
  }
  if(tag.id==ResourceId()) return;
  if(const TextureDescription *texture=m_Ctx.GetTexture(tag.id))
  {
    if(texture->type==TextureType::Buffer)
    {
      auto viewer=m_Ctx.ViewTextureAsBuffer(tag.id,Subresource(),BufferFormatter::GetTextureFormatString(*texture));
      m_Ctx.AddDockWindow(viewer->Widget(),DockReference::AddTo,this);
      return;
    }
    if(!m_Ctx.HasTextureViewer()) m_Ctx.ShowTextureViewer();
    m_Ctx.GetTextureViewer()->ViewTexture(tag.id,CompType::Typeless,true);
  }
  else if(m_Ctx.GetBuffer(tag.id))
  {
    auto viewer=m_Ctx.ViewBuffer(tag.offset,tag.size,tag.id,QString());
    m_Ctx.AddDockWindow(viewer->Widget(),DockReference::AddTo,this);
  }
  else
  {
    if(!m_Ctx.HasResourceInspector()) m_Ctx.ShowResourceInspector();
    m_Ctx.GetResourceInspector()->Inspect(tag.id);
  }
}
void MetalPipelineStateViewer::exportHTML()
{
  QString filename=RDDialog::getSaveFileName(this,tr("Export Metal pipeline state"),QString(),tr("HTML files (*.html)"));
  if(filename.isEmpty()) return;
  QFile output(filename);
  if(!output.open(QIODevice::WriteOnly)) { RDDialog::critical(this,tr("Export failed"),output.errorString()); return; }
  QXmlStreamWriter xml(&output); xml.setAutoFormatting(true);
  xml.writeStartDocument(); xml.writeStartElement(lit("html")); xml.writeStartElement(lit("head"));
  xml.writeTextElement(lit("title"),tr("Metal pipeline state")); xml.writeEndElement(); xml.writeStartElement(lit("body"));
  xml.writeTextElement(lit("h1"),m_Summary->text());
  for(auto tree:m_Trees)
  {
    xml.writeTextElement(lit("h2"),tree->accessibleName()); xml.writeStartElement(lit("table")); xml.writeAttribute(lit("border"),lit("1"));
    xml.writeStartElement(lit("tr"));
    for(int column=0;column<tree->model()->columnCount();column++)
      xml.writeTextElement(lit("th"),tree->model()->headerData(column,Qt::Horizontal).toString());
    xml.writeEndElement();
    for(int row=0;row<tree->topLevelItemCount();row++)
    {
      auto item=tree->topLevelItem(row); xml.writeStartElement(lit("tr"));
      for(int column=0;column<item->dataCount();column++)
      {
        QString value=item->text(column);
        QVariant data=item->data(column,Qt::DisplayRole);
        if(data.canConvert<ResourceId>()) value=ToQStr(data.value<ResourceId>());
        xml.writeTextElement(lit("td"),value);
      }
      xml.writeEndElement();
    }
    xml.writeEndElement();
  }
  xml.writeEndElement(); xml.writeEndElement(); xml.writeEndDocument();
}

void MetalPipelineStateViewer::debugThread()
{
  const auto *reflection=m_Ctx.CurPipelineState().GetShaderReflection(ShaderStage::Compute);
  if(!reflection || !reflection->debugInfo.debuggable) return;
  rdcfixedarray<uint32_t,3> group,thread;
  for(int i=0;i<3;i++) {group[i]=m_Group[i]->value();thread[i]=m_Thread[i]->value();}
  ResourceId pipeline=m_State.pipeline;ShaderDebugTrace *trace=nullptr;std::atomic_bool done(false);
  m_Ctx.Replay().AsyncInvoke([&](IReplayController *controller) {
    trace=controller->DebugThread(group,thread);
    if(trace && !trace->debugger) {controller->FreeTrace(trace);trace=nullptr;}
    done=true;
  });
  ShowProgressDialog(this,tr("Tracing Metal compute thread"),[&done]() {return done.load();});
  if(!trace)
  {RDDialog::critical(this,tr("Metal shader debugging"),tr("Unable to debug this invocation. Check the group/thread coordinates and Debug Messages for compiler or GPU diagnostics."));return;}
  QString context=tr("Metal Group [%1,%2,%3] Thread [%4,%5,%6]")
      .arg(group[0]).arg(group[1]).arg(group[2]).arg(thread[0]).arg(thread[1]).arg(thread[2]);
  IShaderViewer *viewer=m_Ctx.DebugShader(reflection,pipeline,trace,context);
  m_Ctx.AddDockWindow(viewer->Widget(),DockReference::AddTo,this);
}

void MetalPipelineStateViewer::shaderControls(QVBoxLayout *layout,int stage)
{
  auto row=new QHBoxLayout;
  m_ViewShader[stage]=new QPushButton(tr("View Shader"),this);
  m_ViewShader[stage]->setAccessibleName(stage==0 ? tr("View Vertex Shader") : stage==1 ? tr("View Fragment Shader") : tr("View Compute Shader"));
  connect(m_ViewShader[stage],&QPushButton::clicked,this,[this,stage]() {viewShader(stage);});
  row->addWidget(m_ViewShader[stage]);
  if(stage<2)
  {
    for(int i=0;i<2;i++)
    {
      auto spin=m_Invocation[stage][i]=new QSpinBox(this);spin->setMaximum(INT_MAX);
      spin->setPrefix(stage==0 ? (i==0 ? tr("Vertex: "):tr("Instance: ")) : (i==0 ? tr("Pixel X: "):tr("Y: ")));
      row->addWidget(spin);
    }
    m_DebugGraphics[stage]=new QPushButton(stage==0 ? tr("Debug Vertex"):tr("Debug Pixel"),this);
    connect(m_DebugGraphics[stage],&QPushButton::clicked,this,[this,stage]() {debugGraphics(stage);});
    row->addWidget(m_DebugGraphics[stage]);
    m_ShaderStatus[stage]=new QLabel(this);m_ShaderStatus[stage]->setWordWrap(true);
    layout->addLayout(row);layout->addWidget(m_ShaderStatus[stage]);
  }
  else layout->addLayout(row);
  row->addStretch();
}
void MetalPipelineStateViewer::viewShader(int stage)
{
  const auto kind=stage==0 ? ShaderStage::Vertex : stage==1 ? ShaderStage::Pixel : ShaderStage::Compute;
  const auto *reflection=m_Ctx.CurPipelineState().GetShaderReflection(kind);
  if(!reflection) return;
  auto viewer=m_Ctx.ViewShader(reflection,m_State.pipeline);
  m_Ctx.AddDockWindow(viewer->Widget(),DockReference::AddTo,this);
}
void MetalPipelineStateViewer::debugGraphics(int stage)
{
  const auto *reflection=m_Ctx.CurPipelineState().GetShaderReflection(stage==0 ? ShaderStage::Vertex:ShaderStage::Pixel);
  if(!reflection || !reflection->debugInfo.debuggable) return;
  uint32_t x=m_Invocation[stage][0]->value(),y=m_Invocation[stage][1]->value();
  ShaderDebugTrace *trace=nullptr;std::atomic_bool done(false);
  m_Ctx.Replay().AsyncInvoke([&](IReplayController *controller) {
    if(stage==0)
    {
      const auto state=controller->GetMetalPipelineState();
      uint32_t index=x;
      if(state.indexed)
      {
        const auto &ib=state.indexBuffer;
        if((ib.byteStride!=2 && ib.byteStride!=4) || x>=state.count) {done=true;return;}
        auto data=controller->GetBufferData(ib.resourceId,ib.byteOffset+uint64_t(x)*ib.byteStride,ib.byteStride);
        if(data.size()!=ib.byteStride) {done=true;return;}
        index=0;memcpy(&index,data.data(),ib.byteStride);index+=int32_t(state.baseVertex);
      }
      trace=controller->DebugVertex(x,y,index,0);
    }
    else trace=controller->DebugPixel(x,y,DebugPixelInputs());
    if(trace && !trace->debugger) {controller->FreeTrace(trace);trace=nullptr;}
    done=true;
  });
  ShowProgressDialog(this,tr("Tracing Metal shader invocation"),[&done]() {return done.load();});
  if(!trace) {RDDialog::critical(this,tr("Metal shader debugging"),tr("This invocation did not produce a trace. Check coordinates, coverage and Debug Messages."));return;}
  auto viewer=m_Ctx.DebugShader(reflection,m_State.pipeline,trace,tr("Metal %1 [%2,%3]").arg(stage==0 ? tr("Vertex / Instance"):tr("Pixel")).arg(x).arg(y));
  m_Ctx.AddDockWindow(viewer->Widget(),DockReference::AddTo,this);
}
