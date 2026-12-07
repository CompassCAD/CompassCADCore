#include <CCADCore/editor.hpp>
#include <CCADCore/drawing_io.hpp>
#include <CCADCore/backends/opengl.hpp>
#include <QApplication>
#include <QCheckBox>
#include <QButtonGroup>
#include <QKeySequence>
#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLWindow>
#include <QPushButton>
#include <QSurfaceFormat>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <fstream>
#include <functional>
#include <memory>

class Drawing final : public QOpenGLWindow {
public:
    CCADCore::editor::Editor editor;
    std::function<void()> changed;
    QPointF cursor;
    ~Drawing() override { if (backend) { makeCurrent(); backend.reset(); doneCurrent(); } }
    void refresh() { update(); if(changed) changed(); }
private:
    std::unique_ptr<CCADCore::OpenGLBackend> backend;
    void initializeGL() override {
        auto loader=[](const char* name)->void* {return reinterpret_cast<void*>(QOpenGLContext::currentContext()->getProcAddress(name));};
        try {backend=std::make_unique<CCADCore::OpenGLBackend>(loader);} catch(const std::exception& e) {qWarning("OpenGL: %s",e.what());}
    }
    void paintGL() override { if(backend) editor.render(*backend,qRound(width()*devicePixelRatio()),qRound(height()*devicePixelRatio())); }
    void mousePressEvent(QMouseEvent* e) override {if(e->button()!=Qt::LeftButton && e->button()!=Qt::MiddleButton)return; cursor=e->position(); if(e->button()==Qt::MiddleButton){previous=editor.tool();editor.set_tool(CCADCore::editor::Tool::Pan);panning=true;} auto p=cursor*devicePixelRatio();editor.pointer_down(p.x(),p.y());refresh();}
    void mouseMoveEvent(QMouseEvent* e) override {cursor=e->position();auto p=cursor*devicePixelRatio();editor.pointer_move(p.x(),p.y());refresh();}
    void mouseReleaseEvent(QMouseEvent* e) override {if(e->button()!=Qt::LeftButton && e->button()!=Qt::MiddleButton)return; auto p=e->position()*devicePixelRatio();editor.pointer_up(p.x(),p.y());if(panning){editor.set_tool(previous);panning=false;}refresh();}
    void wheelEvent(QWheelEvent* e) override {auto p=e->position()*devicePixelRatio();editor.wheel(p.x(),p.y(),e->angleDelta().y());refresh();}
    void keyPressEvent(QKeyEvent* e) override {using K=CCADCore::editor::Key; if(e->key()==Qt::Key_Delete || e->key()==Qt::Key_Backspace) editor.key_down(K::Delete); else if(e->key()==Qt::Key_Escape) editor.key_down(K::Escape); else if(e->key()==Qt::Key_Return || e->key()==Qt::Key_Enter) editor.key_down(K::Enter); else if(e->matches(QKeySequence::Undo)) editor.undo(); else if(e->matches(QKeySequence::Redo)) editor.redo(); else {QOpenGLWindow::keyPressEvent(e);return;} refresh();}
    bool panning=false; CCADCore::editor::Tool previous=CCADCore::editor::Tool::Select;
};
int main(int argc,char** argv) {
    QSurfaceFormat format;format.setVersion(3,3);format.setProfile(QSurfaceFormat::CoreProfile);QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc,argv); QWidget window; window.setWindowTitle("Compass CAD · Qt");
    window.setStyleSheet("QWidget {background:#11181b;color:#d1e1dc;font-size:12px;} QPushButton,QComboBox {background:#202b2e;border:1px solid #344541;border-radius:4px;padding:6px;} QPushButton:checked {background:#245849;color:#c4ffdd;} QCheckBox {spacing:5px;} QLabel#hud {color:#70e5a1;font-family:monospace;}");
    auto* layout=new QVBoxLayout(&window);layout->setContentsMargins(8,8,8,8);layout->setSpacing(6);
    auto* toolbar=new QHBoxLayout; auto* drawing=new Drawing;
    auto button=[&](const char* text,auto action){auto* b=new QPushButton(text);toolbar->addWidget(b);QObject::connect(b,&QPushButton::clicked,&window,action);return b;};
    button("New",[&]{drawing->editor.new_document();drawing->refresh();});
    auto file=[&](bool save){QString path=save?QFileDialog::getSaveFileName(&window,"Save drawing",{},"Compass drawings (*.ccad)"):QFileDialog::getOpenFileName(&window,"Open drawing",{},"Compass drawings (*.ccad)"); if(path.isEmpty())return;try{if(save){if(!path.endsWith(".ccad",Qt::CaseInsensitive))path+=".ccad";std::ofstream out(path.toStdString(),std::ios::binary);if(!out)throw std::runtime_error("Cannot open file");CCADCore::editor::save_drawing(drawing->editor,out);if(!out)throw std::runtime_error("Cannot write file");}else{std::ifstream in(path.toStdString(),std::ios::binary);if(!in)throw std::runtime_error("Cannot open file");CCADCore::editor::load_drawing(drawing->editor,in);}drawing->refresh();}catch(const std::exception& e){QMessageBox::warning(&window,"Drawing file",e.what());}};
    button("Open",[&]{file(false);});button("Save",[&]{file(true);});button("Undo",[&]{drawing->editor.undo();drawing->refresh();});button("Redo",[&]{drawing->editor.redo();drawing->refresh();});button("Delete",[&]{drawing->editor.delete_selected();drawing->refresh();});auto* labelText=new QLineEdit("Label");
    labelText->setToolTip("Text placed by the Label tool");
    toolbar->addWidget(labelText);
    QObject::connect(labelText,&QLineEdit::textChanged,&window,[drawing](const QString& text){
        drawing->editor.set_text(text.toStdString());
    });
    toolbar->addStretch();layout->addLayout(toolbar);
    auto* tools=new QHBoxLayout; auto* group=new QButtonGroup(&window); group->setExclusive(true);
    using T=CCADCore::editor::Tool; for(auto item:{std::pair<const char*,T>{"Select",T::Select},{"Point",T::Point},{"Line",T::Line},{"Rectangle",T::Rectangle},{"Circle",T::Circle},{"Arc",T::Arc},{"Polygon",T::Polygon},{"Measure",T::Dimension},{"Label",T::Text},{"Pan",T::Pan}}) {auto* b=new QPushButton(item.first);b->setCheckable(true);group->addButton(b);tools->addWidget(b);if(item.second==T::Select)b->setChecked(true);QObject::connect(b,&QPushButton::clicked,&window,[&,tool=item.second]{drawing->editor.set_tool(tool);drawing->refresh();});}
    auto* snap=new QCheckBox("Snap");tools->addWidget(snap);QObject::connect(snap,&QCheckBox::toggled,&window,[&](bool on){drawing->editor.set_snap(on);drawing->refresh();});tools->addStretch();layout->addLayout(tools);
    auto* layers=new QHBoxLayout;layers->addWidget(new QLabel("Layer"));auto* layer=new QComboBox;layer->addItem("Layer 1");layers->addWidget(layer);auto* add=new QPushButton("+ Layer");layers->addWidget(add);auto* visible=new QCheckBox("Visible");auto* locked=new QCheckBox("Locked");visible->setChecked(true);layers->addWidget(visible);layers->addWidget(locked);layers->addStretch();layout->addLayout(layers);
    auto syncLayer=[&]{auto i=static_cast<std::size_t>(layer->currentIndex());if(i>=drawing->editor.layers().size())return;auto l=drawing->editor.layers()[i];visible->blockSignals(true);locked->blockSignals(true);visible->setChecked(l.visible);locked->setChecked(l.locked);visible->blockSignals(false);locked->blockSignals(false);drawing->editor.set_active_layer(i);drawing->refresh();};
    QObject::connect(add,&QPushButton::clicked,&window,[&]{auto i=drawing->editor.add_layer();layer->addItem(QString("Layer %1").arg(i+1));layer->setCurrentIndex(static_cast<int>(i));}); QObject::connect(layer,&QComboBox::currentIndexChanged,&window,[&](int){syncLayer();});
    auto changeLayer=[&]{auto i=static_cast<std::size_t>(layer->currentIndex());drawing->editor.set_layer(i,{visible->isChecked(),locked->isChecked()});drawing->refresh();};QObject::connect(visible,&QCheckBox::toggled,&window,[&](bool){changeLayer();});QObject::connect(locked,&QCheckBox::toggled,&window,[&](bool){changeLayer();});
    auto* container=QWidget::createWindowContainer(drawing);container->setFocusPolicy(Qt::StrongFocus);layout->addWidget(container,1);auto* hud=new QLabel;hud->setObjectName("hud");layout->addWidget(hud);
    drawing->changed=[&]{auto p=drawing->editor.screen_to_world({drawing->cursor.x()*drawing->devicePixelRatio(),drawing->cursor.y()*drawing->devicePixelRatio()});hud->setText(QString("X %1   Y %2    |    %3 components    |    zoom %4    |    wheel zoom · middle drag pan · Enter finish polygon").arg(p.x,0,'f',2).arg(p.y,0,'f',2).arg(drawing->editor.shapes().size()).arg(drawing->editor.camera().zoom,0,'f',2));};drawing->changed();window.resize(1100,720);window.show();return app.exec();
}
