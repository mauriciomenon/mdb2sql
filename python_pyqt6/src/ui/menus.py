# Barra de menu da janela principal: o estilo (altura dos itens), Arquivo, Editar, Exibir, Configuracoes, Ajuda, Sobre
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from PyQt6 import sip
from PyQt6.QtCore import QEvent, QSize, Qt
from PyQt6.QtGui import QAction, QActionGroup, QPalette
from PyQt6.QtWidgets import QApplication, QMenu, QProxyStyle, QStyle, QStyleFactory, QStyleOption, QStyleOptionMenuItem

from ui.data_tab import ROW_CHOICES, ROW_LIMITS
from ui.dialogs import AboutDialog
from ui.top_bar import MENU_HEIGHT
from ui.widgets import SUBMENU_WIDTH, Menu


class MenuBarStyle(QProxyStyle):
    """Estilo do app com os itens da barra de menu de no maximo `height` px (mockup v8: 30; o windows11 dava 32) e, nos
    menus, as marcas do Tauri (dono 10/12): a seta discreta do submenu (▸ na cor apagada) e a bolinha da opcao escolhida
    (● na cor do traco fino; o visto nos itens de ligar e desligar), nos lugares da folha (theme.py).

    !T: QMenuBar hides the items taller than the bar, so a 30 px bar needs items of at most 30 px
    """

    def drawPrimitive(self, element, option, painter, widget=None) -> None:  # noqa: N802 (Qt)
        arrow = element == QStyle.PrimitiveElement.PE_IndicatorArrowRight
        if not isinstance(widget, QMenu) or not (arrow or element == QStyle.PrimitiveElement.PE_IndicatorMenuCheckMark):
            return super().drawPrimitive(element, option, painter, widget)
        painter.setPen(option.palette.color(QPalette.ColorRole.PlaceholderText if arrow else QPalette.ColorRole.Accent))
        # !T: PyQt may hand over a live wrapper of another option class at this address (after a theme switch: a
        # !T: QStyleOptionViewItem with type SO_MenuItem): checkType raised and PyQt closed the app. Cast from the base
        item = sip.cast(sip.cast(option, QStyleOption), QStyleOptionMenuItem) if option.type == QStyleOption.OptionType.SO_MenuItem.value else None
        radio = item is not None and item.checkType == QStyleOptionMenuItem.CheckType.Exclusive
        side = Qt.AlignmentFlag.AlignRight if arrow else Qt.AlignmentFlag.AlignLeft
        painter.drawText(option.rect, side | Qt.AlignmentFlag.AlignVCenter, "▸" if arrow else "●" if radio else "✓")

    def __init__(self, height: int) -> None:
        super().__init__(QStyleFactory.create(QApplication.style().name()))
        self.item_height = height

    def sizeFromContents(self, kind, option, size, widget=None) -> QSize:  # noqa: N802 (Qt)
        result = super().sizeFromContents(kind, option, size, widget)
        if kind == QStyle.ContentsType.CT_MenuBarItem:
            result.setHeight(min(result.height(), self.item_height))
        return result


class Menus:
    """Barra de menu e Sobre."""

    def _create_menus(self) -> None:
        # arvore igual nas 4 versoes (todo botao tem menu); None = separador
        menu_bar = self.menuBar()
        self.menu_style = MenuBarStyle(MENU_HEIGHT)  # !T: setStyle does not take ownership: kept on the window
        self.menu_style.setParent(self)
        menu_bar.setStyle(self.menu_style)
        menu_bar.setFixedHeight(MENU_HEIGHT)
        file_menu, edit_menu, view_menu, self.settings_menu, help_menu = (Menu(self) for _ in range(5))
        for menu in (file_menu, edit_menu, view_menu, self.settings_menu, help_menu):
            menu_bar.addMenu(menu)
        self._t(file_menu.setTitle, "menu.file")
        for item in (self.open_action, self.open_typed_action, self.reload_action, None, self.save_action,
                     self.save_as_action, self.export_menu, None, self.close_db_action, None, self.quit_action):
            self._add_item(file_menu, item)
        # !T: Also on the window: Ctrl+Q still works while a job disables the menu bar (closeEvent asks first)
        self.addAction(self.quit_action)

        self._t(edit_menu.setTitle, "menu.edit")
        for item in (self.copy_action, self.copy_row_action, self.copy_row_header_action, self.copy_log_action, None,
                     self.find_action, self.filter_value_action, self.clear_filters_action, None, self.mark_action,
                     self.unmark_all_action):
            self._add_item(edit_menu, item)

        # Exibir > Linhas: as mesmas 50 / 100 / 500 / 1000 / Ajustar a janela da aba Dados
        self.rows_group = QActionGroup(self)
        self.rows_actions: list[QAction] = []
        for index, limit in enumerate(ROW_CHOICES):
            action = QAction(str(limit), self, checkable=True)
            if index == len(ROW_LIMITS):
                self._t(action.setText, "rows.fit")
            action.triggered.connect(lambda _checked=False, i=index: self.limit_combo.setCurrentIndex(i))
            self.rows_group.addAction(action)
            self.rows_actions.append(action)
        self.rows_actions[self.limit_combo.currentIndex()].setChecked(True)
        self.limit_combo.currentIndexChanged.connect(lambda index: self.rows_actions[index].setChecked(True))
        self._t(view_menu.setTitle, "menu.view")
        rows_menu, scope_menu = Menu(self, SUBMENU_WIDTH), Menu(self, SUBMENU_WIDTH)
        self._t(rows_menu.setTitle, "rows.label")
        rows_menu.addActions(self.rows_actions)
        self._t(scope_menu.setTitle, "scope.name")
        scope_menu.addActions(list(self.scope_actions.values()))
        for item in (self.data_tab_action, self.schema_tab_action, self.sql_tab_action, self.terms_tab_action, None,
                     rows_menu, self.columns_action, scope_menu, self.only_marked_action, self.tables_action,
                     self.favorite_action, None,
                     self.run_sql_action, self.templates_action, self.run_terms_action, None, self.log_action):
            self._add_item(view_menu, item)

        self._t(self.settings_menu.setTitle, "menu.settings")
        for key, actions in (("menu.theme", self.theme_actions), ("menu.language", self.language_actions),
                             ("menu.search_scope", self.default_scope_actions),
                             ("menu.terms_match", self.default_match_actions)):
            submenu = Menu(self, SUBMENU_WIDTH)
            self.settings_menu.addMenu(submenu)
            self._t(submenu.setTitle, key)
            submenu.addActions(list(actions.values()))
        self.settings_menu.addAction(self.show_null_action)
        self.settings_menu.addSeparator()
        self._t(self.settings_menu.addAction("", self.show_preferences).setText, "menu.preferences")

        self._t(help_menu.setTitle, "menu.help")
        self._t(help_menu.addAction("", self.show_about).setText, "menu.about")
        for menu in (self.settings_menu, self.export_menu):  # submenus sem coluna de atalho: a folha reserva a seta
            menu.setProperty("arrows", True)
        for menu in self.findChildren(QMenu):  # todos os menus da janela com as marcas do Tauri
            menu.setStyle(self.menu_style)

    def style_new_menu(self, event) -> None:
        """Os menus criados depois (titulo, linha de status, lista de tabelas e os de celula, que o Qt cria no clique)
        com as mesmas marcas: o estilo entra no polish deles, antes de medir os itens (cubic 4906793698)."""
        if event.type() == QEvent.Type.ChildPolished and isinstance(menu := event.child(), QMenu) and hasattr(self, "menu_style") \
                and not menu.testAttribute(Qt.WidgetAttribute.WA_SetStyle):
            menu.setStyle(self.menu_style)

    def childEvent(self, event) -> None:  # noqa: N802 (Qt)
        super().childEvent(event)
        self.style_new_menu(event)

    def createPopupMenu(self) -> None:  # noqa: N802 (Qt)
        """Sem o menu do Qt de mostrar e esconder Tabelas e Log (clique direito na barra de menus, na barra de cima e
        no titulo do Log): Go, Rust e Zig nao tem (1.5.3)."""
        return None

    @staticmethod
    def _add_item(menu: QMenu, item: QAction | QMenu | None) -> None:
        if item is None:
            menu.addSeparator()
        elif isinstance(item, QMenu):
            menu.addMenu(item)
        else:
            menu.addAction(item)

    def show_about(self) -> None:
        # !T: open() instead of exec(): no nested event loop, so tests and UI Automation do not block
        box = AboutDialog(self)
        box.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose)
        box.open()
