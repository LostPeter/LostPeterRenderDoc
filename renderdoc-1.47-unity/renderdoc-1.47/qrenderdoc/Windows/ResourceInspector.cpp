/******************************************************************************
 * The MIT License (MIT)
 *
 * Copyright (c) 2017-2026 Baldur Karlsson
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

#include "ResourceInspector.h"
#include <QCollator>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QPointer>
#include <QSignalBlocker>
#include <QImage>
#include <QPixmap>
#include <QKeyEvent>
#include <QMenu>
#include "Code/Resources.h"
#include "Widgets/AnnotationDisplay.h"
#include "Widgets/Extended/RDHeaderView.h"
#include "toolwindowmanager/ToolWindowManagerArea.h"
#include "ui_ResourceInspector.h"

static const int ResourceIdRole = Qt::UserRole;
static const int FilterRole = Qt::UserRole + 1;
static const int LastAccessSortRole = Qt::UserRole + 2;

class ResourceListItemModel : public QAbstractItemModel
{
public:
  ResourceListItemModel(QWidget *parent, ICaptureContext &ctx)
      : QAbstractItemModel(parent), m_Ctx(ctx)
  {
  }

  void reset()
  {
    emit beginResetModel();
    emit endResetModel();
  }

  void bumpLastUse(ResourceId id) { m_LastUse[id] = ++m_LastUseIdx; }
  void resetLastUse()
  {
    m_LastUseIdx = 1;
    m_LastUse.clear();
  }

  QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override
  {
    if(row < 0 || row >= rowCount())
      return QModelIndex();

    return createIndex(row, 0);
  }

  QModelIndex parent(const QModelIndex &index) const override { return QModelIndex(); }
  int rowCount(const QModelIndex &parent = QModelIndex()) const override
  {
    return m_Ctx.GetResources().count();
  }
  int columnCount(const QModelIndex &parent = QModelIndex()) const override { return 1; }
  Qt::ItemFlags flags(const QModelIndex &index) const override
  {
    if(!index.isValid())
      return 0;

    return QAbstractItemModel::flags(index);
  }

  QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override
  {
    if(index.isValid())
    {
      const rdcarray<ResourceDescription> &resources = m_Ctx.GetResources();

      if(index.row() < resources.count())
      {
        const ResourceDescription &desc = resources[index.row()];

        if(role == Qt::DisplayRole)
          return m_Ctx.GetResourceName(desc.resourceId);

        if(role == ResourceIdRole)
          return QVariant::fromValue(desc.resourceId);

        if(role == FilterRole)
          return ToQStr(desc.type) + lit(" ") + m_Ctx.GetResourceName(desc.resourceId);

        if(role == LastAccessSortRole)
          return m_LastUse[desc.resourceId];
      }
    }

    return QVariant();
  }

private:
  ICaptureContext &m_Ctx;

  QMap<ResourceId, uint32_t> m_LastUse;
  uint32_t m_LastUseIdx = 1;
};

bool ResourceSorterModel::lessThan(const QModelIndex &source_left, const QModelIndex &source_right) const
{
  if(m_Sort == SortType::Creation)
  {
    return source_left.data(ResourceIdRole).value<ResourceId>() <
           source_right.data(ResourceIdRole).value<ResourceId>();
  }
  else if(m_Sort == SortType::LastAccess)
  {
    uint a = source_left.data(LastAccessSortRole).toUInt();
    uint b = source_right.data(LastAccessSortRole).toUInt();

    // if they're different, sort by access. Otherwise fall through to alphabetical
    // we invert the reason, so that high values (recent access) are first
    if(a != b)
      return a > b;

    return QCollatorSortFilterProxyModel::lessThan(source_left, source_right);
  }

  return QCollatorSortFilterProxyModel::lessThan(source_left, source_right);
}

ResourceInspector::ResourceInspector(ICaptureContext &ctx, QWidget *parent)
    : QFrame(parent), ui(new Ui::ResourceInspector), m_Ctx(ctx)
{
  m_SplitByMarker = ctx.Config().ResourceUsage_SplitByMarker;

  ui->setupUi(this);

  SetResourceNameDisplay(tr("No Resource Selected"));

  ui->resetName->hide();
  ui->resourceNameEdit->hide();
  ui->renameResource->setEnabled(false);

  ui->viewContents->hide();

  m_ResourceModel = new ResourceListItemModel(this, m_Ctx);

  m_FilterModel = new ResourceSorterModel(this);
  m_FilterModel->setSourceModel(m_ResourceModel);
  m_FilterModel->setFilterCaseSensitivity(Qt::CaseInsensitive);
  m_FilterModel->setFilterRole(FilterRole);
  m_FilterModel->sort(0);
  m_FilterModel->collator()->setNumericMode(true);
  m_FilterModel->collator()->setCaseSensitivity(Qt::CaseInsensitive);

  ui->sortType->addItems(
      {tr("Sort alphabetically"), tr("Sort by creation time"), tr("Sort by recently viewed")});
  ui->sortType->adjustSize();

  ui->resourceList->setModel(m_FilterModel);

  m_ChunksModel = new StructuredDataItemModel(this);
  ui->initChunks->setModel(m_ChunksModel);
  m_ChunksModel->setColumns({tr("Parameter"), tr("Value")},
                            {StructuredDataItemModel::Name, StructuredDataItemModel::Value});

  m_delegate = new RichTextViewDelegate(ui->initChunks);
  ui->initChunks->setItemDelegate(m_delegate);

  ui->initChunks->header()->resizeSection(0, 200);

  ui->initChunks->setFont(Formatter::PreferredFont());
  ui->relatedResources->setFont(Formatter::PreferredFont());
  ui->resourceUsage->setFont(Formatter::PreferredFont());

  ui->resourceUsage->setContextMenuPolicy(Qt::CustomContextMenu);
  QObject::connect(ui->resourceUsage, &QWidget::customContextMenuRequested, this,
                   &ResourceInspector::resourceUsage_contextMenu);

  {
    RDHeaderView *header = new RDHeaderView(Qt::Horizontal, this);
    ui->relatedResources->setHeader(header);

    ui->relatedResources->setColumns({tr("Type"), tr("Resource")});
    header->setColumnStretchHints({-1, 1});
  }

  {
    RDHeaderView *header = new RDHeaderView(Qt::Horizontal, this);
    ui->resourceUsage->setHeader(header);

    ui->resourceUsage->setColumns({tr("EID"), tr("Usage"), tr("End Marker")});
    header->setColumnStretchHints({-1, -1, 1});
  }

  QObject::connect(ui->resourceList, &QListView::activated, this,
                   &ResourceInspector::resource_doubleClicked);
  QObject::connect(ui->relatedResources, &QTreeView::activated, this,
                   &ResourceInspector::resource_doubleClicked);

  ui->dockarea->addToolWindow(ui->resourceListWidget, ToolWindowManager::EmptySpace);
  ui->dockarea->setToolWindowProperties(ui->resourceListWidget, ToolWindowManager::HideCloseButton);

  ui->dockarea->addToolWindow(
      ui->relatedResources,
      ToolWindowManager::AreaReference(ToolWindowManager::LeftOf,
                                       ui->dockarea->areaOf(ui->resourceListWidget), 0.75f));
  ui->dockarea->setToolWindowProperties(ui->relatedResources, ToolWindowManager::HideCloseButton);

  ui->dockarea->addToolWindow(ui->initChunks, ToolWindowManager::AreaReference(
                                                  ToolWindowManager::BottomOf,
                                                  ui->dockarea->areaOf(ui->relatedResources), 0.5f));
  ui->dockarea->setToolWindowProperties(ui->initChunks, ToolWindowManager::HideCloseButton);

  ui->dockarea->addToolWindow(
      ui->resourceUsage,
      ToolWindowManager::AreaReference(ToolWindowManager::RightOf,
                                       ui->dockarea->areaOf(ui->relatedResources), 0.5f));
  ui->dockarea->setToolWindowProperties(ui->resourceUsage, ToolWindowManager::HideCloseButton);

  ui->dockarea->setAllowFloatingWindow(false);

  ui->relatedResources->setWindowTitle(tr("Related Resources"));
  ui->initChunks->setWindowTitle(tr("Resource Initialisation Parameters"));
  ui->resourceUsage->setWindowTitle(tr("Usage in Frame"));
  ui->resourceListWidget->setWindowTitle(tr("Resource List"));

  QVBoxLayout *vertical = new QVBoxLayout(this);

  vertical->setSpacing(3);
  vertical->setContentsMargins(3, 3, 3, 3);

  vertical->addWidget(ui->titleWidget);
  m_TexturePreview = new QWidget(this);
  auto previewLayout = new QVBoxLayout(m_TexturePreview);
  previewLayout->setContentsMargins(0, 0, 0, 0);
  m_TextureInfo = new QLabel(m_TexturePreview);
  m_TextureInfo->setWordWrap(true);
  previewLayout->addWidget(m_TextureInfo);
  auto controls = new QHBoxLayout;
  m_PreviewMip = new QComboBox(m_TexturePreview);
  m_PreviewSlice = new QComboBox(m_TexturePreview);
  m_PreviewSample = new QComboBox(m_TexturePreview);
  m_PreviewFlip = new QCheckBox(tr("Flip Y"), m_TexturePreview);
  m_PreviewMip->setAccessibleName(tr("Preview mip"));
  m_PreviewSlice->setAccessibleName(tr("Preview array / face / depth slice"));
  m_PreviewSample->setAccessibleName(tr("Preview sample"));
  controls->addWidget(m_PreviewMip);
  controls->addWidget(m_PreviewSlice);
  controls->addWidget(m_PreviewSample);
  controls->addWidget(m_PreviewFlip);
  controls->addStretch();
  previewLayout->addLayout(controls);
  m_TextureImage = new QLabel(m_TexturePreview);
  m_TextureImage->setAlignment(Qt::AlignCenter);
  m_TextureImage->setFixedHeight(180);
  m_TextureImage->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  m_TextureImage->setAccessibleName(tr("Texture resource preview"));
  previewLayout->addWidget(m_TextureImage);
  m_TexturePreview->hide();
  vertical->addWidget(m_TexturePreview);
  vertical->addWidget(ui->dockarea);
  connect(m_PreviewMip, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { UpdateTexturePreview(false); });
  connect(m_PreviewSlice, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { DisplayTexturePreview(); });
  connect(m_PreviewSample, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { DisplayTexturePreview(); });
  connect(m_PreviewFlip, &QCheckBox::toggled, this,
          [this](bool) { DisplayTexturePreview(); });

  ui->resourceListFilter->setPlaceholderText(tr("Filter..."));

  Inspect(ResourceId());

  m_Ctx.AddCaptureViewer(this);
}

ResourceInspector::~ResourceInspector()
{
  DestroyTexturePreview();
  m_Ctx.BuiltinWindowClosed(this);
  m_Ctx.RemoveCaptureViewer(this);
  delete ui;
}

void ResourceInspector::Inspect(ResourceId id)
{
  if(m_Resource == id)
    return;

  // cancel any rename in progress
  ui->resourceNameEdit->hide();
  ui->resourceName->show();

  if(m_Resource != ResourceId())
    ui->initChunks->saveExpansion(ui->initChunks->getInternalExpansion(qHash(ToQStr(m_Resource))), 0);

  m_Resource = id;
  UpdateTexturePreview(true);

  ui->viewContents->setVisible(m_Ctx.GetTexture(id) || m_Ctx.GetBuffer(id) ||
                               m_Ctx.GetDescriptorStore(id));

  m_Entries.clear();

  if(m_ResourceCacheID != m_Ctx.ResourceNameCacheID())
  {
    m_ResourceCacheID = m_Ctx.ResourceNameCacheID();
    m_ResourceModel->reset();
  }

  m_ResourceModel->bumpLastUse(id);

  m_FilterModel->invalidate();
  m_FilterModel->sort(0);

  if(m_Ctx.HasResourceCustomName(id))
    ui->resetName->show();
  else
    ui->resetName->hide();

  ui->initChunks->setUpdatesEnabled(false);
  ui->resourceUsage->clear();
  ui->resourceUsage->setEnabled(true);

  const SDFile &file = m_Ctx.GetStructuredFile();
  const ResourceDescription *desc = m_Ctx.GetResource(id);

  m_Ctx.Replay().AsyncInvoke([this, id](IReplayController *r) {
    rdcarray<EventUsage> usage = r->GetUsage(id);

    rdcarray<ShaderEntryPoint> entries = r->GetShaderEntryPoints(id);

    GUIInvoke::call(this, [this, entries, usage] {
      if(!entries.isEmpty())
      {
        m_Entries = entries;
        ui->viewContents->setVisible(true);
      }

      ui->resourceUsage->beginUpdate();

      if(usage.size() == 1 && usage[0].eventId == 0 && usage[0].usage == ResourceUsage::Unused)
      {
        ui->resourceUsage->setEnabled(false);

        ui->resourceUsage->addTopLevelItem(new RDTreeWidgetItem(
            {QString(), QString(), tr("Resource usage not tracked for this type of resource")}));
      }
      else if(usage.empty())
      {
        ui->resourceUsage->addTopLevelItem(new RDTreeWidgetItem(
            {QString(), QString(), tr("No static usage observed for this resource")}));
      }
      else
      {
        CombineUsageEvents(m_Ctx, usage, m_SplitByMarker, [this](uint32_t startEID, uint32_t endEID, ResourceUsage use) {
          QString text;

          if(startEID == endEID)
            text = QFormatStr("EID %1").arg(startEID);
          else
            text = QFormatStr("EID %1-%2").arg(startEID).arg(endEID);
          uint32_t eid = m_SplitByMarker ? startEID : endEID;

          QString markerName(GetParentMarkerName(m_Ctx, eid));
          bool hasParent = false;
          QString fullMarkerPath = GetParentMarkerPath(m_Ctx, eid, hasParent);

          RDTreeWidgetItem *item =
              new RDTreeWidgetItem({text, ToQStr(use, m_Ctx.APIProps().pipelineType), markerName});
          item->setData(0, ResourceIdRole, QVariant(endEID));
          item->setData(1, ResourceIdRole, QVariant(endEID));
          item->setData(2, ResourceIdRole, QVariant(endEID));
          item->setToolTip(fullMarkerPath);

          if(hasParent)
          {
            RDTreeWidgetItem *child = new RDTreeWidgetItem({QString(), QString(), fullMarkerPath});
            child->setData(0, ResourceIdRole, QVariant(endEID));
            child->setData(1, ResourceIdRole, QVariant(endEID));
            child->setData(2, ResourceIdRole, QVariant(endEID));
            child->setToolTip(fullMarkerPath);

            item->addChild(child);
          }
          ui->resourceUsage->addTopLevelItem(item);
        });
      }

      ui->resourceUsage->endUpdate();
    });
  });

  if(desc)
  {
    ANALYTIC_SET(UIFeatures.ResourceInspect, true);

    if(m_AnnotationView)
      m_AnnotationView->setAnnotationObject(desc->annotations);

    SetResourceNameDisplay(m_Ctx.GetResourceName(id));

    ui->relatedResources->beginUpdate();
    ui->relatedResources->clear();
    for(ResourceId parent : desc->parentResources)
    {
      RDTreeWidgetItem *item = new RDTreeWidgetItem({tr("Parent"), parent});
      item->setData(0, ResourceIdRole, QVariant::fromValue(parent));
      item->setData(1, ResourceIdRole, QVariant::fromValue(parent));
      ui->relatedResources->addTopLevelItem(item);
    }

    // sort the derived resources by name. Cache the names once, then sort by them
    QVector<QPair<ResourceId, QString>> derivedResources;

    for(ResourceId derived : desc->derivedResources)
      derivedResources.push_back(qMakePair(derived, m_Ctx.GetResourceName(derived)));

    std::sort(derivedResources.begin(), derivedResources.end(),
              [](const QPair<ResourceId, QString> &a, const QPair<ResourceId, QString> &b) -> bool {
                return a.second < b.second;
              });

    for(const QPair<ResourceId, QString> &derived : derivedResources)
    {
      RDTreeWidgetItem *item = new RDTreeWidgetItem({tr("Derived"), derived.first});
      item->setData(0, ResourceIdRole, QVariant::fromValue(derived.first));
      item->setData(1, ResourceIdRole, QVariant::fromValue(derived.first));
      ui->relatedResources->addTopLevelItem(item);
    }
    ui->relatedResources->endUpdate();

    rdcarray<SDObject *> objs;

    for(uint32_t chunk : desc->initialisationChunks)
    {
      if(chunk < file.chunks.size())
        objs.push_back(file.chunks[chunk]);
      else
        qCritical() << "Invalid chunk index" << chunk;
    }

    m_ChunksModel->setObjects(objs);
  }
  else
  {
    m_Resource = ResourceId();
    SetResourceNameDisplay(tr("No Resource Selected"));
    if(m_AnnotationView)
      m_AnnotationView->setAnnotationObject(NULL);
  }

  ui->initChunks->setUpdatesEnabled(true);

  if(m_Resource != ResourceId())
    ui->initChunks->applyExpansion(ui->initChunks->getInternalExpansion(qHash(ToQStr(m_Resource))),
                                   0);
}

void ResourceInspector::RevealParameter(SDObject *param)
{
  if(!param)
    return;

  rdcarray<SDObject *> hierarchy;
  while(param)
  {
    hierarchy.push_back(param);
    param = param->GetParent();
  }

  SDObject *current = hierarchy.back();
  hierarchy.pop_back();

  int rootIdx = m_ChunksModel->objects().indexOf(current);

  if(rootIdx >= 0)
  {
    QModelIndex parent = m_ChunksModel->index(rootIdx, 0);

    while(parent.isValid())
    {
      ui->initChunks->expand(parent);

      SDObject *next = hierarchy.back();
      hierarchy.pop_back();

      QModelIndex item;

      for(size_t i = 0; i < current->NumChildren(); i++)
      {
        if(current->GetChild(i) == next)
        {
          current = next;
          item = parent.child((int)i, 0);
          break;
        }
      }

      parent = item;

      if(hierarchy.empty())
        break;
    }

    ui->initChunks->selectionModel()->select(
        parent, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    ui->initChunks->scrollTo(parent);
  }
}

void ResourceInspector::OnCaptureLoaded()
{
  ui->renameResource->setEnabled(true);

  if(m_Ctx.FrameInfo().containsAnnotations && m_AnnotationView == NULL)
  {
    m_AnnotationView = new AnnotationDisplay(m_Ctx, false, this);
    m_AnnotationView->setWindowTitle(tr("Resource Annotations"));

    ui->dockarea->addToolWindow(
        m_AnnotationView,
        ToolWindowManager::AreaReference(ToolWindowManager::BottomOf,
                                         ui->dockarea->areaOf(ui->relatedResources), 0.5f));
    ui->dockarea->setToolWindowProperties(m_AnnotationView, ToolWindowManager::HideCloseButton);
  }

  m_ResourceModel->reset();
  m_ResourceCacheID = m_Ctx.ResourceNameCacheID();
}

void ResourceInspector::SetResourceNameDisplay(const QString &name)
{
#if defined(RELEASE)
  ui->resourceName->setText(name);
#else
  if(m_Resource != ResourceId())
    ui->resourceName->setText(name + QFormatStr(" (%1)").arg(ToQStr(m_Resource)));
  else
    ui->resourceName->setText(name);
#endif
}

void ResourceInspector::OnCaptureClosed()
{
  DestroyTexturePreview();
  m_TexturePreview->hide();
  m_Resource = ResourceId();

  if(m_AnnotationView)
    m_AnnotationView->setAnnotationObject(NULL);

  ui->renameResource->setEnabled(false);
  ui->resetName->hide();

  SetResourceNameDisplay(tr("No Resource Selected"));

  ui->viewContents->hide();

  m_ResourceModel->reset();
  m_ResourceModel->resetLastUse();

  m_ChunksModel->setObjects({});
  ui->initChunks->clearInternalExpansions();
  ui->relatedResources->clear();
  ui->resourceUsage->clear();
  ui->resourceUsage->setEnabled(true);
}

void ResourceInspector::OnEventChanged(uint32_t eventId)
{
  Inspect(m_Resource);
  DisplayTexturePreview();

  if(m_ResourceCacheID != m_Ctx.ResourceNameCacheID())
  {
    m_ResourceCacheID = m_Ctx.ResourceNameCacheID();
    m_ResourceModel->reset();
    SetResourceNameDisplay(m_Ctx.GetResourceName(m_Resource));
  }
}

void ResourceInspector::on_renameResource_clicked()
{
  if(!ui->resourceNameEdit->isVisible())
  {
    ui->resourceNameEdit->setText(m_Ctx.GetResourceNameUnsuffixed(m_Resource).trimmed());
    ui->resourceName->hide();
    ui->resourceNameEdit->show();
    ui->resourceNameEdit->setFocus();
  }
  else
  {
    QString name = ui->resourceNameEdit->text();

    // apply the edit
    m_Ctx.SetResourceCustomName(m_Resource, name);

    SetResourceNameDisplay(m_Ctx.GetResourceName(m_Resource));

    ui->resourceNameEdit->hide();
    ui->resourceName->show();

    ui->resetName->show();
  }
}

void ResourceInspector::on_resourceNameEdit_keyPress(QKeyEvent *event)
{
  if(event->key() == Qt::Key_Escape)
  {
    // throw away the edit and show the name again
    ui->resourceNameEdit->hide();
    ui->resourceName->show();
  }
  else if(event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
  {
    // apply the edit
    on_renameResource_clicked();
  }
}

void ResourceInspector::on_resetName_clicked()
{
  m_Ctx.SetResourceCustomName(m_Resource, QString());

  SetResourceNameDisplay(m_Ctx.GetResourceName(m_Resource));

  ui->resetName->hide();

  // force a refresh to pick up the new name
  ResourceId id = m_Resource;
  m_Resource = ResourceId();
  Inspect(id);
}

void ResourceInspector::on_sortType_currentIndexChanged(int index)
{
  m_FilterModel->setSortType((ResourceSorterModel::SortType)index);
}

void ResourceInspector::on_cancelResourceListFilter_clicked()
{
  ui->resourceListFilter->setText(QString());
}

void ResourceInspector::on_resourceListFilter_textChanged(const QString &text)
{
  m_FilterModel->setFilterFixedString(text);
}

void ResourceInspector::resource_doubleClicked(const QModelIndex &index)
{
  ResourceId id = index.model()->data(index, ResourceIdRole).value<ResourceId>();
  if(id != ResourceId())
    Inspect(id);

  HighlightUsage();
}

void ResourceInspector::on_viewContents_clicked()
{
  TextureDescription *tex = m_Ctx.GetTexture(m_Resource);
  BufferDescription *buf = m_Ctx.GetBuffer(m_Resource);
  DescriptorStoreDescription *desc = m_Ctx.GetDescriptorStore(m_Resource);

  if(tex)
  {
    if(tex->type == TextureType::Buffer)
    {
      IBufferViewer *viewer = m_Ctx.ViewTextureAsBuffer(
          tex->resourceId, Subresource(), BufferFormatter::GetTextureFormatString(*tex));

      m_Ctx.AddDockWindow(viewer->Widget(), DockReference::AddTo, this);
    }
    else
    {
      if(!m_Ctx.HasTextureViewer())
        m_Ctx.ShowTextureViewer();
      ITextureViewer *viewer = m_Ctx.GetTextureViewer();
      viewer->ViewTexture(tex->resourceId, CompType::Typeless, true);
    }
  }
  else if(buf)
  {
    rdcstr format;

    // Check for __rd_format annotation on this buffer
    const ResourceDescription *resourceDesc = m_Ctx.GetResource(buf->resourceId);
    if(resourceDesc && resourceDesc->annotations)
    {
      const SDObject *formatChild = resourceDesc->annotations->FindChildByKeyPath("__rd_format");
      if(formatChild && formatChild->type.basetype == SDBasic::String)
        format = formatChild->data.str;
    }

    IBufferViewer *viewer = m_Ctx.ViewBuffer(0, buf->length, buf->resourceId, format);

    m_Ctx.AddDockWindow(viewer->Widget(), DockReference::AddTo, this);
  }
  else if(desc)
  {
    IDescriptorViewer *viewer = m_Ctx.ViewDescriptorStore(desc->resourceId);

    m_Ctx.AddDockWindow(viewer->Widget(), DockReference::AddTo, this);
  }
  else if(!m_Entries.isEmpty())
  {
    ShaderEntryPoint entry = m_Entries[0];

    if(m_Entries.count() > 1)
    {
      // TODO need to let the user choose the entry point
    }

    // TODO allow choosing parent pipeline?
    ResourceId pipeid;
    ResourceId id = m_Resource;
    ICaptureContext *ctx = &m_Ctx;
    m_Ctx.Replay().AsyncInvoke([this, ctx, pipeid, id, entry](IReplayController *r) {
      const ShaderReflection *refl = r->GetShader(pipeid, id, entry);

      if(!refl)
        return;

      GUIInvoke::call(this, [ctx, refl] {
        IShaderViewer *viewer = ctx->ViewShader(refl, ResourceId());

        ctx->AddDockWindow(viewer->Widget(), DockReference::MainToolArea, NULL);
      });
    });
  }
}

void ResourceInspector::on_resourceUsage_doubleClicked(const QModelIndex &index)
{
  uint32_t eid = index.model()->data(index, ResourceIdRole).value<uint32_t>();
  if(eid != 0)
    m_Ctx.SetEventID({}, eid, eid);
}

void ResourceInspector::resourceUsage_SplitByMarker_toggled()
{
  m_SplitByMarker = !m_SplitByMarker;
  m_Ctx.Config().ResourceUsage_SplitByMarker = m_SplitByMarker;
  m_Ctx.Config().Save();

  // force a refresh to pick up the new grouping of usage
  ResourceId id = m_Resource;
  m_Resource = ResourceId();
  Inspect(id);
  if(m_SplitByMarker)
    ui->resourceUsage->setColumns({tr("EID"), tr("Usage"), tr("Start Marker")});
  else
    ui->resourceUsage->setColumns({tr("EID"), tr("Usage"), tr("End Marker")});
}

void ResourceInspector::resourceUsage_contextMenu(const QPoint &pos)
{
  QMenu contextMenu(this);
  QAction copyText(tr("Copy"), this);
  QAction splitByMarker(tr("Split By Marker"), this);
  splitByMarker.setCheckable(true);
  splitByMarker.setChecked(m_SplitByMarker);

  RDTreeWidget *resourceUsage = ui->resourceUsage;
  QModelIndex index = resourceUsage->indexAt(pos);

  QObject::connect(&copyText, &QAction::triggered,
                   [resourceUsage, pos, index] { resourceUsage->copyIndex(pos, index); });
  QObject::connect(&splitByMarker, &QAction::triggered,
                   [this] { this->resourceUsage_SplitByMarker_toggled(); });

  contextMenu.addAction(&copyText);
  contextMenu.addAction(&splitByMarker);

  RDDialog::show(&contextMenu, ui->resourceUsage->viewport()->mapToGlobal(pos));
}

void ResourceInspector::enterEvent(QEvent *event)
{
  HighlightUsage();
}

void ResourceInspector::showEvent(QShowEvent *event)
{
  DisplayTexturePreview();
  HighlightUsage();
}

void ResourceInspector::HighlightUsage()
{
  if(m_Resource != ResourceId() && m_Ctx.HasTimelineBar())
    m_Ctx.GetTimelineBar()->HighlightResourceUsage(m_Resource);
}


void ResourceInspector::DestroyTexturePreview()
{
  ++m_PreviewRequest;
  // Drain queued preview work before destroying its native window/output.
  m_Ctx.Replay().BlockInvoke([this](IReplayController *) {
    if(m_PreviewOutput) m_PreviewOutput->Shutdown();
    m_PreviewOutput = NULL;
  });
  m_TextureImage->clear();
}

void ResourceInspector::UpdateTexturePreview(bool reset)
{
  const TextureDescription *tex = m_Ctx.GetTexture(m_Resource);
  const bool visible = tex && tex->type != TextureType::Buffer && !m_Ctx.APIProps().remoteReplay;
  m_TexturePreview->setVisible(visible);
  if(!visible)
  {
    ++m_PreviewRequest;
    return;
  }

  const QSignalBlocker mipBlock(m_PreviewMip), sliceBlock(m_PreviewSlice),
      sampleBlock(m_PreviewSample), flipBlock(m_PreviewFlip);
  if(reset)
  {
    m_TextureImage->clear();
    m_PreviewMip->clear();
    for(uint32_t mip = 0; mip < tex->mips; mip++)
      m_PreviewMip->addItem(tr("Mip %1: %2 × %3 × %4").arg(mip)
                               .arg(qMax(1U, tex->width >> mip))
                               .arg(qMax(1U, tex->height >> mip))
                               .arg(qMax(1U, tex->depth >> mip)));
    m_PreviewSample->clear();
    if(tex->msSamp > 1)
    {
      m_PreviewSample->addItem(tr("Average samples"), ~0U);
      for(uint32_t sample = 0; sample < tex->msSamp; sample++)
        m_PreviewSample->addItem(tr("Sample %1").arg(sample), sample);
    }
    else
      m_PreviewSample->addItem(tr("Sample 0"), 0U);
    m_PreviewFlip->setChecked(false);
  }
  const uint32_t mip = uint32_t(qMax(0, m_PreviewMip->currentIndex()));
  const int oldSlice = reset ? 0 : qMax(0, m_PreviewSlice->currentIndex());
  const uint32_t slices = tex->type == TextureType::Texture3D ? qMax(1U, tex->depth >> mip)
                                                            : qMax(1U, tex->arraysize);
  m_PreviewSlice->clear();
  const char *faces[] = {"+X", "-X", "+Y", "-Y", "+Z", "-Z"};
  for(uint32_t slice = 0; slice < slices; slice++)
  {
    if(tex->cubemap)
      m_PreviewSlice->addItem(tr("Cube %1 / %2").arg(slice / 6).arg(QString::fromLatin1(faces[slice % 6])));
    else
      m_PreviewSlice->addItem((tex->type == TextureType::Texture3D ? tr("Depth slice %1")
                                                               : tr("Array slice %1")).arg(slice));
  }
  m_PreviewSlice->setCurrentIndex(qMin(oldSlice, int(slices - 1)));
  m_PreviewMip->setEnabled(tex->mips > 1);
  m_PreviewSlice->setEnabled(slices > 1);
  m_PreviewSample->setVisible(tex->msSamp > 1);
  m_TextureInfo->setText(tr("%1 | %2 × %3 × %4 | %5 | %6 mip(s), %7 layer(s), %8 sample(s)")
                            .arg(ToQStr(tex->type)).arg(tex->width).arg(tex->height).arg(tex->depth)
                            .arg(QString(tex->format.Name())).arg(tex->mips).arg(tex->arraysize)
                            .arg(tex->msSamp));
  DisplayTexturePreview();
}

void ResourceInspector::DisplayTexturePreview()
{
  const TextureDescription *tex = m_Ctx.GetTexture(m_Resource);
  if(!tex || !m_TexturePreview->isVisible() || m_Ctx.APIProps().remoteReplay)
    return;

  TextureDisplay display;
  display.resourceId = m_Resource;
  display.scale = -1.0f;
  display.subresource.mip = uint32_t(qMax(0, m_PreviewMip->currentIndex()));
  display.subresource.slice = uint32_t(qMax(0, m_PreviewSlice->currentIndex()));
  display.subresource.sample = m_PreviewSample->currentData().toUInt();
  display.flipY = m_PreviewFlip->isChecked();
  display.alpha = false;
  if(tex->format.compType == CompType::Depth || tex->format.type == ResourceFormatType::D32S8 ||
     tex->format.type == ResourceFormatType::D24S8 || tex->format.type == ResourceFormatType::S8)
    display.green = display.blue = false;
  // A small headless replay output avoids stealing/replacing a Cocoa presentation
  // layer when this dock is hidden, shown or moved between tab groups.
  const WindowingData window = CreateHeadlessWindowingData(640, 180);
  const uint64_t request = ++m_PreviewRequest;
  QPointer<ResourceInspector> self(this);
  m_Ctx.Replay().AsyncInvoke(QFormatStr("resource-preview-%1").arg((uintptr_t)this),
                             [self, display, window, request](IReplayController *r) {
    if(!self) return;
    // Requests are ordered on the replay thread. The GUI completion checks the generation
    // so rapid resource/subresource switches never attach a stale output to the widget.
    if(!self->m_PreviewOutput)
      self->m_PreviewOutput = r->CreateOutput(window, ReplayOutputType::Texture);
    if(!self->m_PreviewOutput) return;
    self->m_PreviewOutput->SetTextureDisplay(display);
    self->m_PreviewOutput->Display();
    bytebuf rgb = self->m_PreviewOutput->ReadbackOutputTexture();
    if(rgb.size() != 640 * 180 * 3) return;
    QImage image(rgb.data(), 640, 180, 640 * 3, QImage::Format_RGB888);
    image = image.copy();
    GUIInvoke::call(self, [self, request, image]() {
      if(!self || request != self->m_PreviewRequest) return;
      self->m_TextureImage->setPixmap(QPixmap::fromImage(image));
    });
  });
}
